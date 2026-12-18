# Payplace (MTB Bank): source notes for the billing_service port

Status: written 2026-12-14 from a read of `services/account_service` (branch at the time of reading). The
goal is that a porter never has to open the old code. Every claim cites `file:line`. Secret values
are never copied; settings are named only.

Payplace is a Ukrainian payment gateway (`payplace.ua`, acquiring by MTB Bank). It speaks a
JSON:API-style REST API (`{"data": {"type", "id", "attributes", "relationships"}, "included": [...]}`).
The old code links to its docs: `https://payplace.ua/docs/integration/payments/payment-page/` and
`https://payplace.ua/docs/integration/payouts/common/` (`PayplaceCardPp.h:34-35`).

## 0. File aliases used below

All paths are under `services/account_service/`.

| Alias | Path |
| --- | --- |
| `PP.cpp` | `api/src/api/endpoints/deposit/payplace/PayplacePp.cpp` (base class, 1730 lines) |
| `PP.h` | `api/include/api/endpoints/deposit/payplace/PayplacePp.h` |
| `Card.cpp` / `Card.h` | `.../payplace/PayplaceCardPp.cpp` / `.h` (card variant + the preauth cron) |
| `Iban.cpp` | `.../payplace/PayplaceIbanPp.cpp` |
| `AGP.cpp` / `AGP.h` | `.../payplace/PayplaceAppleGooglePayPp.cpp` / `.h` |
| `Factory.cpp` | `.../payplace/PayplaceFactory.cpp` |
| `Service.cpp`, `TrxStatus.cpp`, `TrxType.cpp`, `Flow.cpp`, `AuthType.cpp`, `FailureReason.cpp`, `Resolution.cpp`, `Utils.cpp` | the enum/utility files in `.../payplace/` (headers same names under `api/include/...`) |
| `DepositAPI.cpp` | `api/src/api/endpoints/deposit/DepositAPI.cpp` (HTTP handlers: deposit request, deposit webhook, PRM deposit approve) |
| `WithdrawalAPI.cpp` | `api/src/api/endpoints/deposit/WithdrawalAPI.cpp` (withdrawal approval pipeline, withdrawal webhook) |
| `AccountAPI.cpp` | `api/src/api/AccountAPI.cpp` (routes, cron start) |
| `PlayerData.cpp` | `api/src/api/endpoints/admin/PlayerData.cpp` (person/card/account match checks) |
| `BC.cpp` | `api/src/api/endpoints/balance/BalanceController.cpp` |
| `PPMysql.cpp` | `api/src/api/endpoints/deposit/PaymentProviderMysqlImpl.cpp` |
| `Settings.cpp` | `api/src/api/Settings.cpp` |
| `JsonKeys.cpp` | `api/src/api/JsonKeys.cpp` (namespace `payplace`, lines ~300-651) |
| `config.tpl` | `api/config/config.local.template` |
| `Util.cpp` | `games/engine/src/engine/utils/Util.cpp` (mask helpers) |
| `ledger-decision.md` | `docs/project-guidelines/decisions/2026-11-05-double-entry-ledger.md` (already lists several of the bugs below as C2.x) |

## 1. Identity

### 1.1 Provider rows (`payment_provider` table, enum `engine::api::PaymentProvider`)

| Variant | id | Enum / DB name | C++ class | Payin (deposit) service | Payout (withdrawal) service | Currency | Created by | Changed by |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| IBAN (bank transfer to MTB invoice) | **18** | `PayplaceIban` ("MTB bank") | `PayplaceIbanPp` | `mtb_uah_invoice` (`Iban.cpp:17-20`) | `mtb_uah` (`Iban.cpp:22-25`) | 6 = UAH | `V1.313` (`migrations/V1.313__add_payplace_payment_provider.sql:2-4`) | V1.317, V1.318, V1.339 (hints) |
| Card (hosted payment page, preauth + capture) | **19** | `PayplaceCard` ("MTB bank") | `PayplaceCardPp` | `payment_card_uah_hpp` (`Card.cpp:312-315`) | `payment_card_uah` (`Card.cpp:317-321`) | 6 = UAH | V1.313 | V1.317, V1.318; **archived** `V1.339:1` (`archived_at = now()`) |
| Apple Pay / Google Pay (hosted page) | **20** | `PayplaceAppleGooglePay` | `PayplaceAppleGooglePayPp` (derives from `PayplaceCardPp`) | `applepay_uah_hpp` or `googlepay_uah_hpp`, picked per request (`AGP.cpp:13-15`) | inherited `payment_card_uah`, but no withdrawal path exists (see 1.3) | 6 = UAH | `V1.346` | none |

Enum ids: `api/engine/include/engine/api/PaymentProvider.h:29-31`; string names `api/engine/src/PaymentProvider.cpp:43-45,73-75`.
`PaymentProviderTools::usesIbanRequisite()` is true only for `PayplaceIban` (`PaymentProvider.cpp:84`).

All three rows: `deposit_fee_ratio = 0, deposit_fee_funds = 0, withdrawal_fee_ratio = 0, withdrawal_fee_funds = 0`
(V1.313:2-4 "no fees (except taxes) decided to calculate by PRM"; V1.346:1-2). Fees are therefore always 0 in
practice, but the code paths compute them (see 5).

### 1.2 Limits and hints (`hints_per_currency_per_payment_provider`, amounts in minor units)

| Provider, currency | min_deposit | max_deposit | default_deposit | deposit_hints | withdrawal_steps | max_withdrawal | default_withdrawal | withdrawal_hints | Source |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 18, UAH | 10000 | 2999900 | 100000 | [20000 … 3500000] | [10000] | 2999900 | 100000 | [20000 … 3500000] | V1.313:20, V1.317:1-5, V1.318, V1.339:3-7 |
| 18, USD (3) | 100 | 115000 | 1000 | [1000 … 50000] | [100] | 69100 | 1000 | [1000 … 50000] | V1.313:21 |
| 19, UAH | 10000 | 2999900 | 100000 | [20000 … 3500000] | [10000] | 2999900 | 100000 | [20000 … 3500000] | V1.313:22, V1.317:7-13, V1.318 |
| 19, USD | 100 | 115000 | 1000 | [1000 … 50000] | [100] | 69100 | 1000 | [1000 … 50000] | V1.313:23 |
| 20, UAH | 10000 | 2999900 | 100000 | [20000 … 3500000] | **[1]** | **1** | **1** | [] | V1.346:18 |

The full hint arrays: `[20000, 50000, 100000, 200000, 500000, 1000000, 2000000, 3500000]` (V1.317) and
`[1000, 2000, 5000, 10000, 30000, 50000]` (V1.313).

Country availability (`payment_provider_per_country`, table created in V1.313:27-37): 18 and 19 for country 233
(Ukraine) (V1.313:62-63); 20 for 233 (V1.346:20-21).

Per-player whitelist (`payment_provider_per_player`, created in V1.346:23-35): provider 20 is whitelisted for player
id 1 only, if it exists (V1.346:39-41). Semantics (`api/src/api/endpoints/deposit/Generic.cpp:183-196`): a provider
with no non-archived rows is visible to everyone; once a row exists, only listed players see it. So **Apple/Google
Pay is effectively a one-player beta**.

Also from V1.313: `player_source_type (15, 'PayplaceQA')` (line 25); `tax_type` 1 PersonalIncome, 2 MilitaryLevy
(65-72); `country_tax` for country 233, currency UAH: PersonalIncome **0.18**, MilitaryLevy **0.05** (74-91);
`transaction.country_tax int` column (93). The country tax is withheld from Payplace payouts (section 2.5).

### 1.3 Deposit / withdrawal support

| Variant | Deposit | Withdrawal |
| --- | --- | --- |
| IBAN (18) | yes: invoice with bank requisites on a hosted page, player pays by bank transfer | yes: payout to an IBAN (`mtb_uah`) |
| Card (19) | yes: hosted page, `flow=delayed_charge` + `tokenize=true` (preauth, then our cron captures or voids) | yes: payout to a card number (`payment_card_uah`); **Mastercard BIN only** (`BC.cpp:2798-2806`, regex setting `getMastercardBinRegex()`) |
| Apple/Google Pay (20) | yes: hosted page, immediate charge (no delayed_charge: see Nuances N3) | no: `WithdrawalAPI.cpp:1466,1518` handle only 18 and 19; hints cap withdrawals at 1 minor unit; `PayplaceCardPp::getPayoutService` has a TODO "also implement for ApplePay/GooglePay" (`Card.cpp:319`) |

Provider 19 is archived (V1.339:1) so it is hidden from the provider list, but all its code paths (webhooks, cron,
withdrawals, PRM approve) still run.

### 1.4 Migrations touching Payplace

| Migration | Effect |
| --- | --- |
| V1.313 | providers 18, 19; hints; `payment_provider_per_country` table + rows; `tax_type`, `country_tax` (UA 18% + 5%); `transaction.country_tax` |
| V1.317 | hints for 18/19 UAH |
| V1.318 | min/max for 18/19 UAH |
| V1.326 | transaction_type 55 `WithdrawalWebhookExpiredByPaymentProvider` (used by Payplace expired payouts) |
| V1.337 | transaction_type 60 `DepositWebhookAuthPending`, 61 `DepositWebhookAuthorized`; update_balance_reason 84, 85 same names (card preauth) |
| V1.339 | archive provider 19; hints for 18 |
| V1.340 | `transaction.commentary VARCHAR(512)` (Payplace writes match-check commentary there) |
| V1.341 | `payment_resolution` table (ids 0-35, see 3.5), `transaction.resolution_id` FK; transaction_type 62-65 `DepositWebhookRefundPending/Refunded/RefundedPartially/RefundFailed`; update_balance_reason 86-89 same names |
| V1.346 | provider 20, hints, country row, `payment_provider_per_player` + whitelist row |
| V1.351 | `player_payment_method.payment_account VARCHAR(255) NOT NULL DEFAULT ''`, unique `(player_id, payment_provider_id, payment_account)`; drops old unique on `data`; backfills card masks from approved (type 5) provider-19 rows' `$.data.attributes.payload.payment_card.mask` and IBAN masks from provider-18 rows' `"sender_iban"` (V1.351:44-90) |

Ids referenced (TransactionType, `api/engine/include/engine/api/TransactionType.h`): 1 DepositRequestedByPlayer,
3 DepositLinkGeneratedByPaymentProvider, 4 DepositLinkGenerationByPaymentProviderFailed,
5 DepositWebhookApprovedByPaymentProvider, 6 DepositWebhookQueuedByPaymentProvider,
7 DepositWebhookDeclinedByPaymentProvider, 8 DepositCurrencyConversionFailed, 11 WithdrawalApprovedByPrm,
14 WithdrawalRequestApprovedByPaymentProvider, 15 WithdrawalRequestDeclinedByPaymentProvider,
16 WithdrawalWebhookApprovedByPaymentProvider, 17 WithdrawalWebhookDeclinedByPaymentProvider,
18 WithdrawalConversionToPaymentProviderCurrencyFailed, 21 WithdrawalWebhookQueuedByPaymentProvider,
28 DepositLinkExpired, 30 DepositWebhookAwaitFiatSent, 31 DepositWebhookAwaitFiatReceived,
55 WithdrawalWebhookExpiredByPaymentProvider, 56 DepositRefundedByPrmPersonMismatch,
57 DepositRefundedByPrmNonVerifiedCard, 58 DepositRefundedByPrmNonVerifiedAccount, 60 DepositWebhookAuthPending,
61 DepositWebhookAuthorized, 62-65 DepositWebhookRefund*, 66 WithdrawalApprovedByRiskManager.

UpdateBalanceReason ids (`games/engine/include/engine/game/UpdateBalanceReason.h`): 5 DepositApproveByPp,
27 WithdrawalWebhookDeclineByPp, 30 WithdrawalRequestApproveByPp, 31 WithdrawalRequestDeclineByPp,
32 WithdrawalCurrencyToPpCurrencyConversionFail, 34 DepositLinkGenerationByPp, 38 DepositQueueByPp,
39 DepositDeclineByPp, 40 DepositCurrencyConversionFail, 44 WithdrawalApproveByPp, 46 DepositRequestByPlayerFail,
47 WithdrawalWebhookQueueByPp, 54 ExpireDepositLink, 80-82 DepositRefundedByPrm*, 84-89 DepositWebhook*.

## 2. Outgoing calls to Payplace

### 2.1 Common transport (all calls)

- Client: cpprestsdk `web::http::client::http_client`, one client per call, URL built by string concatenation.
- **Auth: HTTP Basic.** `prepareBasicAuth(isPayin)` (`PP.cpp:1663-1674`): username = account id, password =
  "auth api key", chosen by variant and direction:

  | Variant | payin (deposit, GET, capture, void) | payout (withdrawal) |
  | --- | --- | --- |
  | IBAN | `payments.payplace.iban.payin.{account_id, auth_api_key}` (`Iban.cpp:27-35`) | `payments.payplace.iban.payout.{account_id, auth_api_key}` (`Iban.cpp:37-45`) |
  | Card and Apple/Google Pay | `payments.payplace.card.payin.{account_id, auth_api_key}` (`Card.cpp:323-331`) | `payments.payplace.card.payout.{account_id, auth_api_key}` (`Card.cpp:333-341`) |

  Apple/Google Pay uses the **card** commerce account (inherits `PayplaceCardPp`; see also `DepositAPI.cpp:1745`).
- No request signature: outgoing requests are authenticated only by Basic auth.
- **Timeout 10 000 ms** (`PP.cpp:1669`). **TLS certificate validation disabled** (`PP.cpp:1671`, bug B1).
- **Headers:** none set explicitly. The body is set with `request.set_body(requestBody.dump())`
  (`PP.cpp:1501,1580,1689`), whose cpprestsdk default Content-Type is `text/plain; charset=utf-8`. No `Accept`.
  Payplace accepts it today; a port should send `Content-Type: application/json` (or `application/vnd.api+json`,
  check with Payplace) and keep behaviour otherwise.
- Body serialization: nlohmann `dump()` (compact, keys in nlohmann's sorted order for `json_t`).
- Response parse: `response.extract_json(true)` (ignores Content-Type), re-serialized and parsed with nlohmann,
  `parse(..., nullptr, false)`; discarded → error.
- **No retries** anywhere. Error → exception → caller records a failed transaction (deposit/withdrawal create)
  or logs and tries again on the next cron tick (GET/capture/void).
- Base URL: setting `payments.payplace.base_url` (env `POKERCASTA_PAYPLACE_API_BASE_URL`, dev default
  `https://gate.payplace.ua`, `scripts/set_default_env_variables.py:275`). Paths: `deposit_url` =
  `/payment-invoices`, `withdrawal_url` = `/payout-invoices` (`config.tpl:463,468`). Note the sample callback's
  `links.self` is `/api/payout-invoices/{id}` (`api/tests/src/tests/PayplacePpTests.cpp:17`), so production's
  base URL may end in `/api`; check the deployed env value.

### 2.2 Create payment invoice (deposit) — `createDepositTransaction` (`PP.cpp:1464-1536`)

`POST {base_url}{deposit_url}` = `POST {base}/payment-invoices`, Basic auth **payin** creds (`PP.cpp:1503`).

Request body (built `PP.cpp:1469-1498`):

```json
{
  "data": {
    "type": "payment-invoices",
    "attributes": {
      "amount": "1234.50",
      "return_url": "<result_url><transaction uuid>",
      "callback_url": "<deposit_webhook_url>",
      "currency": "UAH",
      "service": "payment_card_uah_hpp | mtb_uah_invoice | applepay_uah_hpp | googlepay_uah_hpp",
      "reference_id": "<our transaction uuid>",
      "gateway_options": { "cardgate": { "tokenize": true } },   // PayplaceCard only
      "flow": "delayed_charge",                                    // PayplaceCard only
      "test_mode": false,
      "customer": {
        "reference_id": "<player id as decimal string>",
        "name": "<normalized full name>",
        "individual_tax_id": "<tax id>"
      },
      "metadata": { "purpose": "<payin_purpose>" }
    }
  }
}
```

| Field | Type | How computed | Cite |
| --- | --- | --- | --- |
| `data.type` | string const | `"payment-invoices"` (`PayplaceTrxType::PaymentInvoices`) | `PP.cpp:1470`, `TrxType.cpp:11` |
| `attributes.amount` | **string**, 2 decimals | `format("%1$.2f", totalDepositFunds.amount / 100.0)` — minor units → major with a dot; total = converted amount + fee (fee is 0 by DB config) | `PP.cpp:1472-1473`, `PP.cpp:263-265` |
| `return_url` | string | setting `result_url` + our transaction uuid (template `$WEBSITE_ADDRESS/depositresult?order_id=`) | `PP.cpp:1474`, `config.tpl:467` |
| `callback_url` | string | setting `deposit_webhook_url` (`$API_PUBLIC_HOST/public/payplace/deposit_webhook`); same for every variant | `PP.cpp:1475`, `config.tpl:464` |
| `currency` | string | ISO letters of the provider currency (`CurrencyTools::toString` → `"UAH"`) | `PP.cpp:1476-1477` |
| `service` | string enum | `getPayinService()` per variant (table 1.1) | `PP.cpp:1479` |
| `reference_id` | string | our transaction uuid (generated in `DepositAPI.cpp:315`) — the key that maps callbacks back | `PP.cpp:1480` |
| `gateway_options.cardgate.tokenize` | bool | `true`, only when `getPaymentProvider() == PayplaceCard` | `PP.cpp:1482-1487` |
| `flow` | string enum | `"delayed_charge"`, only for PayplaceCard | `PP.cpp:1486`, `Flow.cpp:12` |
| `test_mode` | bool | `false` for service `mtb_uah_invoice` (comment: "iban payments aren't working for test mode"); otherwise `env != "PROD"` (setting `getApiEnv()`) | `PP.cpp:1489-1491` |
| `customer.reference_id` | string | `std::to_string(playerId)` | `PP.cpp:1493` |
| `customer.name` | string | KYC full name: `normalizeFullName("<last> <first> <middle>")` from `kyc_aml_player_personal_data` (`KycAidClient.cpp:659-683`), normalized again in `PP.cpp:184` (decomposed Unicode, Latin look-alikes, stray spaces; comment: Payplace rejects bad names with "field Name does not match the required format") | `PP.cpp:1494` |
| `customer.individual_tax_id` | string | KYC `taxId` (10-digit Ukrainian RNOKPP in practice) | `PP.cpp:1495` |
| `metadata.purpose` | string | setting `payin_purpose` (dev default is a legal payment-purpose text with code F108 33) | `PP.cpp:1497-1498`, `set_default_env_variables.py:307` |

The caller passes KYC data, not the player's request body, as `body` (`DepositAPI.cpp:450-484`); `full_name` and
`document_id` come from it (`PP.cpp:184,196`); either empty → 400 `DepositInsufficientData` before any HTTP call.
For Apple/Google Pay the handler copies `platform` from the player body into it (`DepositAPI.cpp:482`).

Response: must be **201 Created** (`PP.cpp:1516-1522`), else error. Read fields:
- `data.id` (string): Payplace invoice id → stored as `transaction.payment_provider_transaction_id` (`PP.cpp:369`).
- `data.attributes.hpp_url` (string): redirect URL returned to the player as `url` (`PP.cpp:383-385`).
Missing `data`/`attributes` → failure "invalid deposit response structure"; missing `hpp_url` → "no redirect url
retrieved" (`PP.cpp:322-330`).

Error handling (`PP.cpp:1524-1533`): any exception (network, timeout, bad JSON, non-201) becomes
`InternalErrorException(DepositPreparationFailed, "...", {response: what(), request: requestBody})`. `requestDeposit`
catches it and records `DepositLinkGenerationByPaymentProviderFailed` (5.1), returning `{"error": {code, description}}`
which the handler turns into a 500 (`DepositAPI.cpp:202-214`).

Player-facing response on success: `{"url": hpp_url, "transaction_uuid": uuid}` (`PP.cpp:383-385`).

### 2.3 Get payment invoice — `getTransaction` (`PP.cpp:1618-1661`)

`GET {base}{deposit_url}/{externalId}` = `GET {base}/payment-invoices/{payplace invoice id}`, Basic auth payin
creds of the instance (the cron runs as `PayplaceCardPp`, so **card payin creds**, even for Apple/Google Pay rows).
The parameter is named `transactionUuid` but the cron passes the Payplace id (`Card.cpp:117`).

Response: must be **200** (`PP.cpp:1637-1643`). Body may be an array; the cron takes element 0 if so
(`Card.cpp:118`). Read: `data.attributes.status`, `processed_amount` / `amount`, `currency`, `fee`, and
`payload.payment_card.{mask, network}` (through `checkCardDataMatch`). Errors → `InternalErrorException(DepositTransactionsPullFailed)`.
Only used by the preauth cron (4.1).

### 2.4 Capture / void an authorization — `authorizeDepositTransaction` (`PP.cpp:1676-1729`)

`POST {base}{deposit_url}/{externalId}/{capture|void}` (`PP.cpp:1691-1694`), Basic auth payin creds passed in
(`Card.cpp:48`). Body:

```json
{ "data": { "id": "<payplace invoice id>", "type": "payment-invoices" } }
```

Partial capture is not used: no amount is sent (the `totalDepositFunds` parameter is ignored; callers pass `{}`,
`Card.cpp:172,187`). Response must be **200** (`PP.cpp:1705-1711`); the body is not read. Errors →
`InternalErrorException(DepositAuthorizationFailed)`. `PayplaceAuthType` path segment values: `capture`, `void`
(`AuthType.cpp:9-13`).

### 2.5 Create payout invoice (withdrawal) — `createWithdrawalTransaction` (`PP.cpp:1538-1616`)

`POST {base}{withdrawal_url}` = `POST {base}/payout-invoices`, Basic auth **payout** creds (`PP.cpp:1582-1583`).

```json
{
  "data": {
    "type": "payout-invoices",
    "attributes": {
      "service": "payment_card_uah | mtb_uah",
      "amount": "850.00",
      "callback_url": "<withdrawal_webhook_url>",
      "currency": "UAH",
      "reference_id": "<withdrawal transaction uuid>",
      "test_mode": true,
      "customer": { "name": "<normalized KYC full name>", "individual_tax_id": "<KYC tax id>", "reference_id": "<player id>" },
      "metadata": { "purpose": "<payout_purpose>", "tax": "0" },           // tax only for IBAN
      "fields": { "iban": "<UA...>" } | { "card_number": "<full PAN>" },
      "description": "<payout_purpose>",                                     // IBAN only
      "options": { "allow_partially": false, "auto_process": true }          // IBAN only
    }
  }
}
```

| Field | Type | How computed | Cite |
| --- | --- | --- | --- |
| `data.type` | string const | `"payout-invoices"` | `PP.cpp:1545`, `TrxType.cpp:12` |
| `service` | string enum | `getPayoutService()`: card `payment_card_uah`, IBAN `mtb_uah` | `PP.cpp:1547` |
| `amount` | string, `%.2f` | **net** payout: `convert(gross) − convert(fee) − convert(countryTax)`, each converted to UAH separately (fee ratio 0; country tax = ceil(gross × 0.18) + ceil(gross × 0.05) per tax type) | `PP.cpp:1389-1392,1548-1549`, `BasePp.cpp:83-105` |
| `callback_url` | string | setting `withdrawal_webhook_url` (`$API_PUBLIC_HOST/public/payplace/withdrawal_webhook`) | `PP.cpp:1550`, `config.tpl:469` |
| `currency` | string | `"UAH"` | `PP.cpp:1551-1552` |
| `reference_id` | string | the withdrawal lifecycle uuid (`transactionInfo.second`) | `PP.cpp:1553` |
| `test_mode` | bool | `env != "PROD"` for **both** card and IBAN (deposit forces false for IBAN; payout doesn't) | `PP.cpp:1554` |
| `customer.name` | string | `normalizeFullName(cardHolderName)`; the caller sets cardHolderName to the KYC full name | `PP.cpp:1556-1557`, `WithdrawalAPI.cpp:1484,1536` |
| `customer.individual_tax_id` | string | KYC tax id (`documentId`) | `PP.cpp:1558-1559`, `WithdrawalAPI.cpp:1488,1540` |
| `customer.reference_id` | string | player id | `PP.cpp:1560-1561` |
| `metadata.purpose` | string | setting `payout_purpose` (legal text F108 45) | `PP.cpp:1563-1564` |
| IBAN: `fields.iban` | string | `withdrawalParameters.getAccount()` (player-entered or a stored full IBAN) | `PP.cpp:1568` |
| IBAN: `description` | string | setting `payout_purpose` again | `PP.cpp:1569` |
| IBAN: `options.allow_partially` | bool | `false` | `PP.cpp:1570` |
| IBAN: `options.auto_process` | bool | `true` | `PP.cpp:1571` |
| IBAN: `metadata.tax` | string | `"0"` | `PP.cpp:1572` |
| Card: `fields.card_number` | string | full PAN `withdrawalParameters.getCardNumber()` | `PP.cpp:1576` |

Response must be **201** (`PP.cpp:1596-1602`). Read `data.id` → stored as the external id of the
`WithdrawalRequestApprovedByPaymentProvider` row (`PP.cpp:1434`); missing `data.attributes` → failure
(`PP.cpp:1398-1401`). Errors → `InternalErrorException(WithdrawalPreparationFailed)`.

When this is called: not by the player. A player withdrawal request only reserves money; the payout is created when
a PRM / FinDir / risk manager approves (`approveWithdrawalByPrmV2`, `WithdrawalAPI.cpp:1688-1786`, and the risk review
at `WithdrawalAPI.cpp:905-964`) → `finalizeWithdrawalApproval` → `PayplaceIbanPp{db}.requestWithdrawal` /
`PayplaceCardPp{}.requestWithdrawal` (`WithdrawalAPI.cpp:1466-1560`).
`PayplacePp::approveWithdrawalByPrm` itself is an empty stub returning `{}` (`PP.cpp:52-55`).

## 3. Incoming callbacks (webhooks)

### 3.1 Routes

| Path (old) | Method | Handler | Validator |
| --- | --- | --- | --- |
| `/public/payplace/deposit_webhook` | POST | `AccountAPI::processPayplaceDepositWebhook` (`DepositAPI.cpp:1703-1920`) | `OrderedBodyValidator` (body parsed as order-preserving JSON) (`AccountAPI.cpp:1152`) |
| `/public/payplace/withdrawal_webhook` | POST | `AccountAPI::processPayplaceWithdrawalWebhook` (`WithdrawalAPI.cpp:2089-2226`) | `OrderedBodyValidator` (`AccountAPI.cpp:1176`) |

No auth middleware applies to `/public/payplace/...` (`AccountAPI.cpp:100-120` only guards `/private/`,
`/public/telegram/`, `/am/`). Authentication is the signature alone.

### 3.2 Signature verification (both webhooks)

`DepositAPI.cpp:1709-1763`, `WithdrawalAPI.cpp:2095-2133`, algorithm in `PayplacePp::createPayplaceSignatureRaw`
(`PP.cpp:1451-1462`):

1. Read raw header `x-signature` (`JsonKeys.cpp` `getXSignature()` = `"x-signature"`). Missing → 400
   "Invalid Payplace header provided - no 'x-signature' is found".
2. Parse the **raw body** with nlohmann (`json_t::parse(request.body())`, throws on bad JSON → 500).
3. Read the service id to pick the key:
   - deposit: `data.relationships["payment-service"].data.id` (`DepositAPI.cpp:1717-1721`);
   - withdrawal: `data.relationships["payout-service"].data.id` (`WithdrawalAPI.cpp:2103-2107`).
   `.at()` chain: any missing level throws → 500.
4. Key by service:

   | Webhook | service id | Provider | Private key setting |
   | --- | --- | --- | --- |
   | deposit | `mtb_uah_invoice` | 18 | `payments.payplace.iban.payin.private_api_key` |
   | deposit | `payment_card_uah_hpp` | 19 | `payments.payplace.card.payin.private_api_key` |
   | deposit | `applepay_uah_hpp`, `googlepay_uah_hpp` | 20 | `payments.payplace.card.payin.private_api_key` (same commerce account as card, `DepositAPI.cpp:1745`) |
   | withdrawal | `payment_card_uah` | 19 | `payments.payplace.card.payout.private_api_key` |
   | withdrawal | `mtb_uah` | 18 | `payments.payplace.iban.payout.private_api_key` |
   | either | anything else | — | 400 "Unimplemented or unprocessable Payplace service provided: …" |

5. `message = privateKey + rawBody + privateKey` (byte concatenation, raw body exactly as received — the
   comment "Payplace preserves exact byte order of the request body to sign").
6. `digest = SHA1(message)` (20 bytes, `OpenSSLTools::sha1`, `api/src/api/OpenSSLTools.cpp:333-339`).
7. `signature = base64(digest)`, standard alphabet with `=` padding, **no newline** (`encodeBytesToBase64(.., false)`
   sets `BIO_FLAGS_BASE64_NO_NL`, `OpenSSLTools.cpp:187-197`). 28 characters.
8. Compare `x-signature == signature` with plain `!=` (case-sensitive, not constant-time). Mismatch → 400
   "Signature check failed".

A unit test pins the algorithm with a real-shaped payout callback (`api/tests/src/tests/PayplacePpTests.cpp:12-24`);
port it as a golden test (its key is a sandbox `sk_test_…` key in the test file; don't copy it into new docs).

The verification happens before any DB access; the body is then handed to the provider object: the deposit handler
passes the validator's ordered body (`DepositAPI.cpp:1774`), the withdrawal handler passes the re-parsed
`json_t` (`WithdrawalAPI.cpp:2144`), so the stored copy of a withdrawal callback has nlohmann-sorted keys.

### 3.3 Deposit callback payload (fields read)

```
data.id                                   string   Payplace invoice id → transaction.payment_provider_transaction_id
data.attributes.reference_id              string   our transaction uuid (lookup key)
data.attributes.status                    string   PayplaceTrxStatus
data.attributes.resolution                string   PayplaceResolutionStatus (mixed case values)
data.attributes.failure_reason            string|null  PayplaceFailureReason
data.attributes.processed_amount          number|null  preferred amount, major units
data.attributes.amount                    number   fallback amount, major units
data.attributes.currency                  string   "UAH"
data.attributes.fee                       number   major units
data.attributes.rrn                       string|null  for fiscal receipt
data.attributes.approval_code             string|null  for fiscal receipt
data.attributes.payload.payment_card.mask     string  e.g. "512381******0000" (card, Apple/Google Pay)
data.attributes.payload.payment_card.network  string  "visa" | "mastercard" (case-insensitive)
data.attributes.payload.sender_iban           string  IBAN deposits
data.attributes.payload.sender_identifycode   string  IBAN deposits: payer's tax id
data.attributes.payload.platpurpose           string  IBAN deposits: payment purpose text
data.attributes.payload.sender_name           string  key exists in JsonKeys, not read
data.relationships["payment-service"].data.id string  service id (routes key and match checks)
included[0].attributes.name               string   customer name (echo of what we sent, trimmed)
included[0].attributes.individual_tax_id  string   customer tax id
```

Cites: `PP.cpp:391-403,441,497-512,559-568,587-597,640-661,692-700,752-757,771,828-922`, `PlayerData.cpp:2503-2575,2596-2609`.

Sample of a real callback shape (payout; deposit is analogous with `payment-invoices`/`payment-service`):
`PayplacePpTests.cpp:17`. Attributes seen there: `status, resolution, amount (number), payout_amount,
currency, service_currency, service_amount, service_payout_amount, reference_id, test_mode, description, fee,
writeoff, exchange_rate, failed (unix seconds), processed, processed_amount, processed_fee, processed_writeoff,
metadata{tax, purpose}, created, updated, fields{card_number (masked)}, callback_url, source, context{card{reference_id}},
callback_logs[], moderation_required, payload{payment_card{network, issuer_name, issuer_country}}, failure_reason,
payouts[]`; relationships `payout-service`, `payout-method`, `customer`; `links.self`; `included[]` of type
`customers` with `reference_id, email, name, phone, individual_tax_id, first_name, surname, patronymic, …`.
**Amounts are JSON numbers in callbacks, strings in our requests and in `payouts[].amount`.**

### 3.4 Deposit callback processing — `PayplacePp::processDepositWebhook` (`PP.cpp:388-826`)

1. `data` and `data.attributes` must be present and non-null, else 400 (code 0) (`PP.cpp:391-399`).
2. Look up the **latest** `transaction` row by `uuid = attributes.reference_id` (`order by id desc limit 1`,
   `PP.cpp:405-419`). None → 400 `DepositNoTransactionUuid`.
3. **Duplicate / finished guard** (`PP.cpp:426-438`): latest type in {5 Approved, 7 Declined, 28 LinkExpired} →
   400 `DepositAlreadyFinished` "transaction is already finished"; in {56, 57, 58 RefundedByPrm*} → 400
   `DepositAlreadyFinished` "transaction is already refunded". No row lock, no mutex.
4. Load the player's first non-archived non-empty email (for the fiscal receipt) (`PP.cpp:443-455`).
5. Parse `status`, `resolution` → `PaymentResolution` (only if not Invalid), `failure_reason` (`PP.cpp:497-512`).
6. Map status (table below). Then compute funds:
   `rawAmount = processed_amount if present and non-null else amount` read as **int64**; `amount = rawAmount * 100`;
   `currency = attributes.currency`; funds converted to base currency (`ExchangeCalculator::fromPaymentCurToBaseCur`);
   conversion failure → `DepositCurrencyConversionFailed` row (5.1) and 500 (`PP.cpp:752-769`).
   `fee = attributes.fee (int64) * 100`, put in the base-currency money config without conversion (`PP.cpp:771-772`).
7. One `updateBalance` with the chosen type/reason, delta = base-currency paid funds, fee, external id = `data.id`,
   request = response = the full callback (`formPaymentProviderBodies`, `api/include/api/endpoints/deposit/PaymentProviderBodies.h:15-19`),
   `resolution_id`, `commentary` (`PP.cpp:774-797`).
8. If approved: `saveApprovedPaymentMethod` (4.4), errors swallowed and logged (`PP.cpp:799-813`). Commit.
9. Return `{transaction_type, player_id, transaction_uuid, delta, fiscal_request, failure_reason_id, resolution_id}`.

Status → our transaction (deposit):

| Payplace `status` | Condition | TransactionType | UpdateBalanceReason | Balance effect | Cite |
| --- | --- | --- | --- | --- | --- |
| `created` | | 6 DepositWebhookQueuedByPaymentProvider | DepositQueueByPp | none (row only) | `PP.cpp:526-531` |
| `refund_pending` | | 62 DepositWebhookRefundPending | DepositWebhookRefundPending | none | `PP.cpp:532-538` |
| `refunded` | | 63 DepositWebhookRefunded | DepositWebhookRefunded | none | `PP.cpp:539-544` |
| `partially_refunded` | | 64 DepositWebhookRefundedPartially | DepositWebhookRefundedPartially | none | `PP.cpp:545-550` |
| `refund_failed` | | 65 DepositWebhookRefundFailed | DepositWebhookRefundFailed | none | `PP.cpp:551-556` |
| `processed` | person mismatch (`included[0]` name/tax id vs KYC) | 56 DepositRefundedByPrmPersonMismatch | DepositRefundedByPrmPersonMismatch | none; commentary saved | `PP.cpp:576-585` |
| `processed` | service card/AGP and `skip_cardholder_check` false: person check again | 56 | same | none | `PP.cpp:599-613` |
| `processed` | service `payment_card_uah_hpp`, card mask not among KYC verified cards (or no mask) | 57 DepositRefundedByPrmNonVerifiedCard | DepositRefundedByPrmNonVerifiedCard | none | `PP.cpp:620-634`, `PlayerData.cpp:2496-2578` |
| `processed` | service `mtb_uah_invoice`, tax id not matched | 56 PersonMismatch or 58 NonVerifiedAccount | same names | none | `PP.cpp:666-680`, `PlayerData.cpp:2580-2650` |
| `processed` | service Apple/Google Pay | 5 Approved (no ownership check, DPAN) | DepositApproveByPp | **credit available** | `PP.cpp:635-665` |
| `processed` | all checks pass | 5 DepositWebhookApprovedByPaymentProvider | DepositApproveByPp | **credit available**, deposit bonus, deposit-limit usage | `PP.cpp:615-616`, `BC.cpp:1031-1099` |
| `processed` | other service id | — | — | 400 "unsupported payment service" | `PP.cpp:681-684` |
| `processed` | `included` empty | — | — | 400 `DepositInsufficientData` | `PP.cpp:561-564` |
| `processed` | customer name or tax id empty | — | — | 400 | `PP.cpp:570-573` |
| `processed` | relationship missing | — | — | 400 | `PP.cpp:587-593` |
| `verify_failed`, `process_failed` | `resolution == expired` | 28 DepositLinkExpired | ExpireDepositLink | none | `PP.cpp:704-711` |
| `verify_failed`, `process_failed` | otherwise | 7 DepositWebhookDeclinedByPaymentProvider | DepositDeclineByPp | none | `PP.cpp:712-717` |
| `verified`, `process_pending` | | 30 DepositWebhookAwaitFiatSent | DepositQueueByPp | none | `PP.cpp:719-726` |
| `authorize_pending` | | 31 DepositWebhookAwaitFiatReceived | DepositQueueByPp | none | `PP.cpp:727-733` |
| `expired` | | 28 DepositLinkExpired | ExpireDepositLink | none | `PP.cpp:734-739` |
| unknown / empty | | — | — | 400 `IncorrectDepositWebhookStatus` | `PP.cpp:740-744` |
| `authorized`, `authorize_failed`, `void_pending`, `voided`, `charged_back`, `partially_charged_back` | | — | — | **400** `IncorrectDepositWebhookStatus` (default branch) | `PP.cpp:745-749` |

"Balance effect: none" means `BalanceController::updateBalance` only inserts the `transaction` row for these
reasons (`BC.cpp:258-298`).

Fiscal data on approval: card: `cardNumber = raw mask`, `paymentNetwork` from `payload.payment_card.network`
(`PlayerData.cpp:2562-2575`); Apple/Google Pay: same fields from the payload (`PP.cpp:640-661`); all approvals:
`rrn`, `approval_code` if present (`PP.cpp:692-700`); `funds` = paid funds in **provider currency** (`PP.cpp:760`).

Handler reaction to the result (`DepositAPI.cpp:1774-1906`); the HTTP answer to Payplace is always **200 with an
empty body** on success (`fireOkResponse(request, writer)`, `api/src/api/utils/ResponseUtils.cpp:67-75`), **400**
`{"error":{...}}` on `BadRequestException`, **500** `{"error":{"code":0,"description":"internal error"}}` otherwise:

| Result type | Side effects before the 200 |
| --- | --- |
| 5 Approved | `notifyBalanceUpdated(DepositApproveByPp, delta)`, `notifyBonusesUpdated`; if provider ≠ IBAN: push `fiscal_request` JSON to RabbitMQ queue `getRabbitMqFiscalProcessorServiceRequestQueue()` (failure logged CRITICAL, not fatal). **IBAN falls through** into the Declined case (bug B4) |
| 7 Declined | `notifyBalanceUpdated(DepositDeclineByPp, failure_reason_id, resolution_id)` |
| 56 / 57 / 58 | `notifyBalanceUpdated(<same-named reason>, delta)` |
| 30, 31, 6, 60, 61, 62-65, 28, DepositWebhookDispute | nothing |
| other | 400 "unknown transaction type" |

### 3.5 Enum tables

**PayplaceTrxStatus** (`TrxStatus.h:8-32`, strings `TrxStatus.cpp:9-57`; Ukrainian comments translated):

| Value | String | Meaning | `isFinal` |
| --- | --- | --- | --- |
| 0 Invalid | `invalid` | — | no |
| 1 Created | `created` | invoice created, processing not started | no |
| 2 Expired | `expired` | invoice lifetime exceeded (`invoice_lifetime`) | yes |
| 3 ProcessPending | `process_pending` | result unknown for now | no |
| 4 Processed | `processed` | paid; refund/chargeback still possible | yes |
| 5 ProcessFailed | `process_failed` | payment failed | yes |
| 6 RefundPending | `refund_pending` | refund result unknown | no |
| 7 PartiallyRefunded | `partially_refunded` | refund of less than the invoice amount | yes |
| 8 Refunded | `refunded` | fully refunded | yes |
| 9 RefundFailed | `refund_failed` | refund failed | yes |
| 10 ChargedBack | `charged_back` | full chargeback by issuer | yes |
| 11 PartiallyChargedBack | `partially_charged_back` | partial chargeback | yes |
| 12 Verified | `verified` | verified, ready for further processing | yes |
| 13 VerifyFailed | `verify_failed` | verification failed | yes |
| 14 AuthorizePending | `authorize_pending` | authorization requested | no |
| 15 Authorized | `authorized` | authorized (funds held) | no |
| 16 AuthorizeFailed | `authorize_failed` | authorization declined | yes |
| 17 VoidPending | `void_pending` | void requested | no |
| 18 Voided | `voided` | hold released | yes |
| 19 PartiallyProcessed | **missing from both string maps** | payout processed for less than requested | no |
| 20 Terminated | **missing from both string maps** | payout cancelled before processing | no |

`isFinal` (`TrxStatus.cpp:78-99`) is never called.

**PayplaceTrxType** (`TrxType.h`, `TrxType.cpp:9-24`): 0 `invalid`, 1 PaymentInvoices `payment-invoices` (payin),
2 PayoutInvoices `payout-invoices` (payout).

**PayplaceService** (`api/include/.../PayplaceService.h:8-18`, `Service.cpp:9-33`): 0 `invalid`,
1 MtbUahInvoice `mtb_uah_invoice` (payin IBAN), 2 PaymentCardUah `payment_card_uah` (payout card),
3 ApplePayUahHpp `applepay_uah_hpp`, 4 GooglePayUahHpp `googlepay_uah_hpp`, 5 PaymentCardUahHpp
`payment_card_uah_hpp` (payin card), 6 MtbUahPayout `mtb_uah` (payout IBAN).

**PayplaceFlow** (`Flow.cpp:9-24`): 0 `invalid`, 1 Verify `verify` (unused), 2 DelayedCharge `delayed_charge`.

**PayplaceAuthType** (`AuthType.cpp:9-24`): 0 `invalid`, 1 Capture `capture`, 2 Void `void` (URL path segments).

**PayplaceFailureReason** (`FailureReason.h:8-20`, `FailureReason.cpp:9-45`): 0 `invalid` (also for empty/null),
1 Unknown `unknown` (any unrecognized non-empty string; note `"unknown"` itself is **not** in `fromString`, so it maps
to Unknown by the fallback), 2 `limit_customer_number_day`, 3 `limit_customer_sum_month`, 4 `limit_card_sum_month`,
5 `limit_card_number_day`, 6 `customer_data_empty`, 7 `foreign_card`, 8 `visa_blocked`. The int is sent to clients
as `failure_reason_id` (webhook notification `DepositAPI.cpp:1817-1832`; transaction details `Generic.cpp:589-607`,
re-parsed from the stored `payment_provider_response`).

**PayplaceResolutionStatus** (`Resolution.h:10-71`, strings `Resolution.cpp:9-141`) and its mapping to our
`engine::api::PaymentResolution` (`Resolution.cpp:158-225`; table `payment_resolution`, V1.341). Strings are
lowercase except five UPPERCASE ones:

| # | Payplace string | Meaning (translated) | → PaymentResolution (id) |
| --- | --- | --- | --- |
| 0 | `invalid` | — | Invalid (0) |
| 1 | `ok` | request completed (success or failure) | Ok (35) |
| 2 | `antifraud_error` | blocked by issuer/acquirer security | DeclinedError (9) |
| 3 | `card_status_is_restricted_for_provider` | card restricted by acquirer | CardStatusIsRestrictedForProvider (27) |
| 4 | `client_auth_failed` | cardholder authorization failed | ClientAuthFailed (14) |
| 5 | `customer_is_blocked` | customer blocked by support | InvalidAccount (29) |
| 6 | `card_expired` | expiry passed or wrong | CardExpired (3) |
| 7 | `declined_error` | issuer decline, no detail | DeclinedError (9) |
| 8 | `duplicated_transaction` | duplicate | InvalidRequest (24) |
| 9 | `expired` | abandoned at card entry/pay/3DS | Expired (33) |
| 10 | `functionality_is_not_permitted` | issuer restriction | FunctionalityIsNotPermitted (28) |
| 11 | `gateway_internal_error` | processing internal error | GatewayInternalError (17) |
| 12 | `general_fatal_error` | failed due to difficulties | ProcessFailed (31) |
| 13 | `insufficient_funds` | not enough funds | InsufficientFunds (1) |
| 14 | `invalid_amount` | amount violates issuer limits | InvalidAmount (22) |
| 15 | `invalid_card` | card invalid/closed/blocked | InvalidCard (5) |
| 16 | `invalid_card_status` | card usage restricted | InvalidCard (5) |
| 17 | `invalid_details` | details failed acquirer validation | InvalidRequest (24) |
| 18 | `issuer_unavailable` | issuer unavailable | IssuerUnavailable (20) |
| 19 | `limit_violation` | card/customer limit exceeded | LimitViolation (11) |
| 20 | `lost_or_stolen_card` | lost or stolen | InvalidCard (5) |
| 21 | `processing_error` | processing error | ProcessingError (16) |
| 22 | `provider_fatal_error` | acquirer-side error | ProviderFatalError (19) |
| 23 | `routing_error` | declined by routing settings | RoutingError (30) |
| 24 | `timeout` | timeout at some stage | Timeout (13) |
| 25 | `blocked_by_firewall` | antifraud system | DeclinedError (9) |
| 26 | `auth_3ds_required` | 3-D Secure required | CardVerificationFailed (15) |
| 27 | `auth_otp_required` | OTP required | CardVerificationFailed (15) |
| 28 | `auth_fatal_error` | card authorization failed | AuthorizeFailed (34) |
| 29 | `card_3ds_enrolled` | card needs 3-D Secure | CardVerificationFailed (15) |
| 30 | `card_blocked_by_invalid_pin` | blocked after wrong PINs | PinTriesLimitWasReached (25) |
| 31 | `card_lost` | card considered lost | InvalidCard (5) |
| 32 | `card_not_3ds_enrolled` | card doesn't support 3-D Secure | CardVerificationFailed (15) |
| 33 | `card_restricted` | processing restricted | CardRestricted (26) |
| 34 | `card_restricted_by_acquirer` | acquirer restricts | CardStatusIsRestrictedForProvider (27) |
| 35 | `invalid_card_type` | invalid card type | InvalidCardType (7) |
| 36 | `card_verification_failed` | verification failed | CardVerificationFailed (15) |
| 37 | `general_decline` | decline, no detail | GeneralDecline (10) |
| 38 | `invalid_3ds_code` | wrong 3-D Secure code | CardVerificationFailed (15) |
| 39 | `invalid_cvv` | wrong CVV | InvalidCvv (2) |
| 40 | `ACCESS_DENIED` | not authorized for the operation | InvalidCredentials (23) |
| 41 | `INVALID_CREDENTIALS` | bad auth parameters | InvalidCredentials (23) |
| 42 | `INVALID_PAN` | bad PAN | InvalidPan (6) |
| 43 | `INVALID_REQUEST` | bad request format | InvalidRequest (24) |
| 44 | `TRANSACTION_NOT_FOUND` | transaction not found | InvalidRequest (24) |
| 45 | `card_is_lost` | lost | InvalidCard (5) |
| 46 | `card_is_stolen` | stolen | InvalidCard (5) |
| 47 | `card_status_is_restricted` | usage restricted | CardRestricted (26) |
| 48 | `card_usage_frequency_limit_violation` | frequency limit | CardUsageFrequencyLimitViolation (12) |
| 49 | `fatal_card_expired` | card expired | CardExpired (3) |
| 50 | `fatal_timeout` | connection timed out | Timeout (13) |
| 51 | `issuer_decline` | issuer declined, contact bank | IssuerDecline (8) |
| 52 | `pin_tries_limit_was_reached` | PIN tries limit | PinTriesLimitWasReached (25) |
| 53 | `provider_error` | provider error | ProviderError (18) |
| 54 | `fatal_issuer_unavailable` | issuer unavailable | FatalIssuerUnavailable (21) |
| 55 | `invalid_account` | invalid account | InvalidAccount (29) |
| 56 | `INVALID_TOKEN` | bad token | InvalidCredentials (23) |
| 57 | `error` | error, result final | ProcessFailed (31) |
| 58 | `invalid_expire_date` | wrong expiry | InvalidExpireDate (4) |

PaymentResolution ids 32 VerifyFailed is never produced by Payplace. Unknown resolution strings → Invalid →
`resolution_id` stays NULL (`PP.cpp:504-507`). 3-D Secure is entirely on Payplace's hosted page; we only see it as
resolutions 26-29, 32, 38.

### 3.6 Withdrawal callback processing — `PayplacePp::processWithdrawalWebhook` (`PP.cpp:924-1243`)

Fields read: `data.id`, `data.attributes.{reference_id, status, amount (int64), currency, fields.card_number,
payload.payment_card.network, payouts[]{rrn (string), approval_code (string), amount (string, parsed with
parseMoneyFromDoubleString(…, 2)), currency}}`, `data.relationships["payout-service"].data.id` (routing only).

1. `data`/`attributes` present, else 400 (`PP.cpp:927-935`).
2. Latest row by uuid; none → 400 `WithdrawalNoTransactionUuid`; latest type 16 WithdrawalWebhookApproved → 400
   `WithdrawalAlreadyFinished` (`PP.cpp:942-962`). **Only the approved state is guarded** (bug B6).
3. `getLatestWithdrawalApprovalAmounts(uuid)`: latest row of type 11 WithdrawalApprovedByPrm or 66
   WithdrawalApprovedByRiskManager (`api/src/api/endpoints/deposit/WithdrawalApprovalLookup.cpp:11-31`); none → 500.
4. Latest type-14 `WithdrawalRequestApprovedByPaymentProvider` row of this provider for this uuid; none → 500; its
   currency must be UAH, else 500 (`PP.cpp:976-993`). Used only for the fiscal `funds` (gross UAH amount).
5. Map status:

| Payplace `status` | TransactionType | UpdateBalanceReason | Balance effect | Cite |
| --- | --- | --- | --- | --- |
| `processed`, `partially_processed`* | 16 WithdrawalWebhookApprovedByPaymentProvider | WithdrawalApproveByPp | pending_withdrawal −(approval amount + fee) (`BC.cpp:1315-1345`) | `PP.cpp:1024-1091` |
| `terminated`*, `process_failed` | 17 WithdrawalWebhookDeclinedByPaymentProvider | WithdrawalWebhookDeclineByPp | refund: available +X, pending −X (`withdrawalCancel`, `BC.cpp:1258-1313`) | `PP.cpp:1092-1098` |
| `process_pending` | 21 WithdrawalWebhookQueuedByPaymentProvider | WithdrawalWebhookQueueByPp | none | `PP.cpp:1099-1104` |
| `expired` | 55 WithdrawalWebhookExpiredByPaymentProvider | WithdrawalWebhookDeclineByPp | refund (as declined) | `PP.cpp:1105-1110` |
| unknown/empty | — | — | 400 `IncorrectWithdrawalWebhookStatus` | `PP.cpp:1111-1120` |

\* `partially_processed` and `terminated` are not in `PayplaceTrxStatusTools::fromString`, so they arrive as
Invalid → 400 (bug B3). The unit-test sample callback has `"status":"terminated"`.

6. Card only, on processed: build `fiscalDto.payouts` from `payouts[]` (each must have string `rrn`,
   `approval_code`, `amount`, else 400 with deposit error codes), `cardNumber` from `fields.card_number` (masked),
   `paymentNetwork` from `payload.payment_card.network` (`PP.cpp:1030-1088`).
7. `amount = attributes.amount (int64) * 100`, `currency` → base-currency conversion used **only to get the money
   config**; failure → type 18 row, reason WithdrawalCurrencyToPpCurrencyConversionFail (refund) and 500
   (`PP.cpp:1123-1178`). The webhook's amount is otherwise ignored.
8. `updateBalance(type, fee = latest row's fee, delta = {base config, approval.amount}, external id = data.id,
   request = response = callback)`; commit (`PP.cpp:1180-1237`). Country tax is not passed (`TransactionParams`
   slot `{}`).
9. Returns `{transaction_type, player_id, transaction_uuid[, fiscal_request]}`.

Handler (`WithdrawalAPI.cpp:2144-2205`): empty result → 500. Approved → push `fiscal_request` to the fiscal RabbitMQ
queue (**IBAN included**, unlike deposits), `notifyBalanceUpdated(WithdrawalApproveByPp)`, 200 `{}`; Declined →
notify WithdrawalWebhookDeclineByPp, 200 `{}`; Expired and Queued → notify **WithdrawalWebhookQueueByPp**, 200 `{}`;
other → 400. Errors: 400 / 500 with detailed JSON.

## 4. Polling, auth/capture/void, resolutions, payment accounts

### 4.1 Card preauth reconciliation cron — `PayplaceCardPp::process()` (`Card.cpp:42-295`)

Started once per API process at startup (`AccountAPI.cpp:431-433`), stopped at shutdown (`AccountAPI.cpp:479-483`).
Loop period: setting `payments.payplace.check_deposit_frequency_ms` (env default 15000) via a condition-variable wait
(`Card.cpp:287-294`).

Each tick:

1. Take a fresh pool connection (`Card.cpp:46`), Basic-auth config with card payin creds (`Card.cpp:48`).
2. Select pending deposits: for provider ids {19, 20}, the latest row per uuid (`max(id) group by uuid`) whose type
   is **60 DepositWebhookAuthPending** (`Card.cpp:56-84`). Rows: player id, uuid, Payplace id, provider id.
3. For each (sequentially, one at a time; errors are per-deposit, logged, retried next tick):
   - empty Payplace id → skip with warning (`Card.cpp:111-115`);
   - `GET /payment-invoices/{id}` (2.3); unexpected shape → skip;
   - status **`authorized`**:
     - `checkCardDataMatch` (KYC verified card masks vs `payload.payment_card.mask`) (`Card.cpp:145-155`);
     - amount = `processed_amount` or `amount` (int64) × 100, converted to base currency; conversion failure →
       **void** the hold and stop (no row written, so the deposit stays AuthPending and is polled again; the next GET
       says `voided` → decline) (`Card.cpp:159-179`);
     - fee = `fee` × 100;
     - checks OK → **capture**, mismatch → **void** (`Card.cpp:184-194`); HTTP failure → log, no row, retry next tick;
     - write row: OK → type 61 DepositWebhookAuthorized / reason DepositWebhookAuthorized; mismatch → 57
       DepositRefundedByPrmNonVerifiedCard / reason same; response = the GET body; external id = Payplace id; no
       balance change (`Card.cpp:196-205`); `notifyBalanceUpdated(reason)` (`Card.cpp:207`).
   - status **`voided`** or **`authorize_failed`**: amount = `amount` × 100, converted; row 7
     DepositWebhookDeclinedByPaymentProvider / DepositDeclineByPp (no balance change); notify (`Card.cpp:211-253`).
   - anything else (`created`, `authorize_pending`, `processed`, `expired`, …): ignored, polled again next tick
     forever (`Card.cpp:255-256`).
4. Log a summary (captured / voided / declined ids, elapsed ms).

The money is credited later by the `processed` deposit webhook that Payplace sends after the capture (3.4), whose
duplicate guard sees latest type 61 and proceeds.

Full card deposit lifecycle: `1 DepositRequestedByPlayer` → `60 DepositWebhookAuthPending` (invoice created) →
player pays on the hosted page (3DS there) → cron: GET `authorized` → capture → `61 DepositWebhookAuthorized` →
webhook `processed` → checks → `5 Approved` (credit) or `56/57` (held for PRM).

IBAN lifecycle: `1` → `3 DepositLinkGeneratedByPaymentProvider` → (player transfers money with the purpose text) →
webhook `processed` → `5` or `56/58`. Optional intermediates `6`, `30`, `31`; failures `7`, `28`.

Apple/Google Pay lifecycle: `1` → `3` → webhook `processed` → `5` (no ownership check). No preauth.

### 4.2 PRM approval of a held deposit — `PayplacePp::approveDepositByPrm` (`PP.cpp:57-174`)

Route `POST /private/deposit_approve` (`AccountAPI.cpp:1163`), handler `DepositAPI.cpp:1922-2018`: body
`transaction_uuid` (required), `telegram_user_id` (→ comment "Deposit approved by Telegram user id: N") or `comment`;
holds the process-local `m_TransactionMutex`; only providers 18 and 19 (`DepositAPI.cpp:1957-1960`, Apple/Google Pay
rejected).

1. Latest row by uuid; must be 56, 57 or 58, else 400 `IncorrectPreviousTransactionTypeId` (`PP.cpp:79-87`).
2. Funds = that row's amount/currency/money type (base currency).
3. Card only: the row's stored `payment_provider_response` must have `data.attributes.rrn` and `approval_code`
   (non-null), else 400 `DepositNoRrn` / `DepositNoApprovalCode` (`PP.cpp:113-140`).
4. `updateBalance(type 5 Approved, fee = row fee, comment)` with reason DepositApproveByPp → **credit** (`PP.cpp:142-166`).
5. Handler: notify DepositApproveByPp + bonuses, push fiscal (non-IBAN), commit, 200 `{}`.

No call to Payplace: the money must already be with us (captured / transferred). See bug B9 for the voided-card case.

### 4.3 Resolutions / disputes

There is no dispute API call and no chargeback handling. "Resolution" is only the `resolution` attribute of callbacks,
mapped to `transaction.resolution_id` (3.5) and forwarded as `resolution_id` with the decline notification
(`DepositAPI.cpp:1818-1832`). Refund statuses produce state-only rows and only before the deposit is credited
(ledger-decision.md C2.10 and the table under it). `charged_back` / `partially_charged_back` → 400.

### 4.4 Payment-account storage — `saveApprovedPaymentMethod` (`PP.cpp:828-922`)

Called inside the approval DB transaction, after the balance update, exceptions swallowed (`PP.cpp:799-813`). Table
`player_payment_method (player_id, payment_provider_id, data = '', payment_account)`; `savePaymentMethod` is
select-then-insert, idempotent per `(player, provider, account)`, swallows its own errors (`PPMysql.cpp:171-204`).

- **Card (provider 19)** (`PP.cpp:830-865`): mask `payload.payment_card.mask` ("512381******0000") → replace each run
  of `*` with `+` → `normalizeCardMask(…, 6)` keeps the first 6 digits (`Util.cpp:156-166`) → "512381+0000"; save for
  provider 19. Then find the KYC card row matching prefix/suffix (`KycAmlMysqlImpl::findByCardMask`, non-archived); if
  it has an `iban_mask`, also save that mask for provider **18**.
- **IBAN (provider 18)** (`PP.cpp:866-921`): prefer the first `UA\d{27}` found in `payload.platpurpose`
  (`Utils.cpp:47-52`), else `payload.sender_iban`; must match `UA\d+` and be ≥ 12 chars; save the **full IBAN** for
  provider 18 (comment: so withdrawals can match exactly; `getPlayerPaymentAccounts` masks it for display,
  `PPMysql.cpp:239-241`). Then KYC row with `iban_mask == getMaskIban(iban)` (`Util.cpp:130-149`: remove spaces, first 8
  chars + "+" + last 4); if it has a `card_mask`, save it for provider **19**.
- Apple/Google Pay: nothing saved.

Use of stored accounts: a withdrawal may reference a `player_payment_method` id; the stored account is sent as-is to
Payplace, so a mask (contains `+`) is refused: "payment method has no full stored requisite" (`WithdrawalAPI.cpp:660-698`).
Withdrawal requisite checks (`BC.cpp:3046-3140`): card → needs a successful deposit, KYC card match on 6+4 digits,
and a stored payment account matching the PAN; IBAN → needs a successful deposit and (KYC IBAN mask match or a stored
deposit account match), and an IBAN must be given. Card payouts must also pass `getMastercardBinRegex()` (`BC.cpp:2798-2806`).
Card withdrawal additionally calls `matchWithdrawalAndDepositCard` (KYC card masks, no archived filter) → 400
`WithdrawalCardNotMatchingDeposit` (`PP.cpp:1256-1262`, `BasePp.cpp:113-127`).

### 4.5 Match checks (business rules to port)

- `checkPersonDataMatch` (`PlayerData.cpp:2452-2494`): KYC full name (trimmed) vs callback name: equal after
  `boost::to_lower_copy` (ASCII-only lowercasing) or callback empty; tax id exact or callback empty. No KYC data → 500.
  Commentary text: "Full name and tax ID mismatch: …", "Full name mismatch: …", "Tax ID mismatch: …".
- `checkCardDataMatch` (`PlayerData.cpp:2496-2578`): no payload card / no mask → 57 with commentary; mask normalized
  as in 4.4, compared by prefix/suffix against `kyc_aml_cards_data.card_mask` of non-archived
  `kyc_aml_card_status` rows (`cardMaskMatchesPrefixSuffix`, `Util.cpp:168-203`: stored masks containing `*` or no
  `+` never match); no match → 57 "Card mask '…' not found among verified cards of the player […]".
- `checkAccountDataMatch` (IBAN, `PlayerData.cpp:2580-2650`): no KYC → 58; `payload.sender_identifycode == KYC tax
  id` → OK; else first standalone 10-digit number in `platpurpose` (`Utils.cpp:40-45`) equal to tax id → OK (name
  extracted with `extractFullNameFromPaymentPurpose` only for the commentary: marker "Платник <name> ІПН", or text
  before the first `/`, or the stored name as substring); a different 10-digit number → 56; nothing → 58.

## 5. Balance and DB effects per step

All writes go through `BalanceController::updateBalance(playerId, TransactionParams, UpdateBalanceParams, …)`, which
inserts a `transaction` row (type, amount = delta, fee, country_tax, provider id, player_payment_method_id, uuid,
`payment_provider_transaction_id`, `request_to_payment_provider`, `payment_provider_response`, card holder, pix,
document id, `resolution_id`, `commentary`) and, depending on the reason, changes `balance` and writes
`balance_audit` (`BC.cpp:194-365`).

### 5.1 Deposit

| Step | Where | Type | Reason | Delta | Balance | Stored request / response |
| --- | --- | --- | --- | --- | --- | --- |
| player requests | `DepositAPI.cpp:383-391` (committed before the Payplace call) | 1 | DepositLinkGenerationByPp | requested funds | none | player body / — |
| currency conversion fails | `PP.cpp:208-241` | 8 | DepositCurrencyConversionFail | funds | none | KYC map dump / error text |
| invoice creation fails | `PP.cpp:283-316` | 4 | DepositRequestByPlayerFail | base funds, fee | none | our request / Payplace response or error |
| unexpected exception in provider code | `DepositAPI.cpp:512-537` | 4 | DepositLinkGenerationByPpFail | funds | none | |
| invoice created (IBAN, AGP) | `PP.cpp:352-381` | 3 | DepositLinkGenerationByPp | base funds, fee, ext id | none | our request / Payplace response |
| invoice created (card) | same | **60** | DepositLinkGenerationByPp | same | none | same |
| cron: authorized + captured | `Card.cpp:196-205` | 61 | DepositWebhookAuthorized | base paid funds | none | — / GET body |
| cron: authorized + mismatch (voided) | same | 57 | DepositRefundedByPrmNonVerifiedCard | same | none | — / GET body |
| cron: voided / authorize_failed | `Card.cpp:226-248` | 7 | DepositDeclineByPp | base amount | none | — / GET body |
| webhook (see 3.4) | `PP.cpp:774-797` | per table | per table | base paid funds | credit only for 5 | callback / callback |
| PRM approve | `PP.cpp:145-166` | 5 | DepositApproveByPp | stored row funds | credit | — |

Credit (`depositApproveByPaymentProvider`, `BC.cpp:1031-1099`): `updateDepositBonus`, deposit-limit usage
(`player_limit` increment), `balance.available += delta`, transaction row, `balance_audit`. Notifications and bonus
refresh are sent by the HTTP handler after commit (deposit webhook) or before commit (PRM approve, `DepositAPI.cpp:1974-1998`).

### 5.2 Withdrawal (Payplace part only)

Before Payplace: player request moves gross amount available → pending (reason WithdrawalRequestByPlayer, fee/tax not
added, `WithdrawalAPI.cpp:600`, `BC.cpp:1101-1130`); PRM/risk approval writes type 11/66 (no balance change, `BC.cpp:274-275`).

| Step | Where | Type | Reason | Delta | Balance |
| --- | --- | --- | --- | --- | --- |
| card doesn't match KYC | `PP.cpp:1256-1262` | — | — | — | 400, nothing written by Payplace code |
| conversion to UAH fails (amount, fee or tax) | `PP.cpp:1280-1324,1363-1387` | 18 | WithdrawalCurrencyToPpCurrencyConversionFail | base funds | refund pending → available |
| no traffic country | `PP.cpp:1372-1378` | 15 | WithdrawalRequestDeclineByPp | base funds | refund |
| payout creation fails | `PP.cpp:1326-1361,1394-1421` | 15 WithdrawalRequestDeclinedByPaymentProvider | WithdrawalRequestDeclineByPp | base funds | refund (`withdrawalCancel`, `BC.cpp:355-364`) |
| payout created | `PP.cpp:1423-1446` | 14 | WithdrawalRequestApproveByPp | **UAH** gross converted funds, fee = UAH fee, country_tax = UAH tax, ext id, card holder, pix = (card ? pix : ""), document id | none |
| webhook processed | `PP.cpp:1213-1237` | 16 | WithdrawalApproveByPp | base approval amount, fee = latest row fee | pending −(amount + fee) |
| webhook process_failed / expired | `PP.cpp:1180-1210` | 17 / 55 | WithdrawalWebhookDeclineByPp | base approval amount, fee | available +(amount+fee), pending −(amount+fee) |
| webhook process_pending | same | 21 | WithdrawalWebhookQueueByPp | same | none |

## 6. Settings (names only)

Config path `payments.payplace.*` (`Settings.cpp:585-616`, template `config.tpl:432-472`, env defaults
`scripts/set_default_env_variables.py:263-318`):

| Key | Env | Meaning | Used |
| --- | --- | --- | --- |
| `base_url` | `POKERCASTA_PAYPLACE_API_BASE_URL` | API base | yes |
| `deposit_url` | (literal `/payment-invoices`) | payin collection path | yes |
| `withdrawal_url` | (literal `/payout-invoices`) | payout collection path | yes |
| `deposit_webhook_url` | `$API_PUBLIC_HOST/public/payplace/deposit_webhook` | our `callback_url` for invoices | yes |
| `withdrawal_webhook_url` | `$API_PUBLIC_HOST/public/payplace/withdrawal_webhook` | our `callback_url` for payouts | yes |
| `result_url` | `$WEBSITE_ADDRESS/depositresult?order_id=` | `return_url` prefix, uuid appended | yes |
| `payin_purpose` | `POKERCASTA_PAYPLACE_PAYIN_PURPOSE` | invoice `metadata.purpose` (legal text) | yes |
| `payout_purpose` | `POKERCASTA_PAYPLACE_PAYOUT_PURPOSE` | payout `metadata.purpose` and IBAN `description` | yes |
| `deposit_description` | literal "Deposit to PokerCasta" | — | **unused** |
| `check_deposit_frequency_ms` | `POKERCASTA_PAYPLACE_CHECK_DEPOSIT_FREQUENCY_MS` (15000) | cron period | yes |
| `skip_cardholder_check` | `POKERCASTA_PAYPLACE_SKIP_CARDHOLDER_CHECK` (false) | intended to skip the name check for card/wallet (test cards have no holder) | effectively **no-op** (bug B5) |
| `card.payin.account_id` / `auth_api_key` | `POKERCASTA_PAYPLACE_CARD_PAYIN_*` | Basic auth for card + wallet invoices, GET, capture, void | yes (secret) |
| `card.payin.private_api_key` | | webhook signature key for card + wallet deposits | yes (secret) |
| `card.payin.public_api_key` | | — | **unused** |
| `card.payout.account_id` / `auth_api_key` | `POKERCASTA_PAYPLACE_CARD_PAYOUT_*` | Basic auth for card payouts | yes (secret) |
| `card.payout.private_api_key` | | signature key for card payout callbacks | yes (secret) |
| `card.payout.public_api_key` | | — | unused |
| `iban.payin.{account_id, auth_api_key}` | `POKERCASTA_PAYPLACE_IBAN_PAYIN_*` | Basic auth for IBAN invoices | yes (secret) |
| `iban.payin.private_api_key` | | signature key for IBAN deposit callbacks | yes (secret) |
| `iban.payout.{account_id, auth_api_key}` | `POKERCASTA_PAYPLACE_IBAN_PAYOUT_*` | Basic auth for IBAN payouts | yes (secret) |
| `iban.payout.private_api_key` | | signature key for IBAN payout callbacks | yes (secret) |
| `*.public_api_key` (all four) | | — | unused |

Other settings read on these paths: `getApiEnv()` (`"PROD"` → `test_mode=false`), `getBaseRealMoneyCurrency()`,
`getMastercardBinRegex()`, `getRabbitMqFiscalProcessorServiceRequestQueue()`.

## 7. Nuances (easy to lose in a port)

- **N1 Signature over raw bytes.** Verify against the exact received body bytes, before any JSON parsing or
  re-serialization; key = SHA1(key‖body‖key), base64 with padding. The key choice depends on a field inside the body,
  so the body is parsed once untrusted (only to pick the key) before verification.
- **N2 Four credential sets, two directions.** Payin vs payout and IBAN vs card are separate Payplace commerce accounts
  with separate Basic-auth pairs and signing keys. Apple/Google Pay shares card payin.
- **N3 Wallets are not preauth.** Only `PayplaceCard` sends `tokenize`/`delayed_charge` and starts at type 60
  (`PP.cpp:353-356,1482-1487`). The cron also selects provider 20 (`Card.cpp:54-58`), but provider-20 rows never have
  type 60, so that part is dead; the comment there is wrong.
- **N4 Apple vs Google is decided by `platform`** in the player's deposit request: `ios`, `macos`, `osx`,
  `apple computer, inc.` → Apple Pay; anything else including missing/unknown → Google Pay (`AGP.cpp:13-15`,
  `api/engine/src/OsType.cpp:37-39`).
- **N5 Amount formats differ by direction.** Requests: string `"%.2f"` major units. Callbacks / GET: JSON numbers
  (major units). `payouts[].amount`: string. Minor units internally (× 100).
- **N6 We credit what Payplace says was paid** (`processed_amount`, else `amount`), converted at the current rate, not
  what the player asked for.
- **N7 Payouts are net of Ukrainian country tax** (18% PIT + 5% military levy, each ceil'ed separately on the gross,
  `BasePp.cpp:93-100`) and fee; the fiscal receipt carries the gross UAH amount; the ledger debits gross from pending.
- **N8 `test_mode`:** IBAN invoices always live; IBAN payouts follow the env. Only `env == "PROD"` is live.
- **N9 Payplace id vs our uuid.** Our uuid goes out as `reference_id` and comes back as `attributes.reference_id`;
  Payplace's `data.id` is stored as the external id and is what GET/capture/void use.
- **N10 Callback answer:** 200 with an empty body (deposit) or `{}` (withdrawal); 400 for "already finished", unknown
  statuses and data problems. Whether Payplace retries on 400/500 is not visible in the code; today many legitimate
  late callbacks get 400 (refunds after credit, `authorized`/`voided` for card invoices).
- **N11 Person check on deposits** compares the `included[0]` customer, which is the customer we created from KYC, so
  it nearly always passes; the real ownership checks are card mask vs KYC (card) and tax id in the bank transfer
  (IBAN).
- **N12 KYC data is required** for every Payplace deposit/withdrawal (`DepositAPI.cpp:450-479`,
  `WithdrawalAPI.cpp:1470-1527`); the customer name sent is the normalized KYC full name "Last First Middle".
- **N13 Mastercard-only card payouts** (`BC.cpp:2798-2806`).
- **N14 Stored accounts:** full IBAN for provider 18 (masked on read), "6digits+4digits" for provider 19, and cross-linked
  KYC companions (masks) for the other provider. Withdrawals refuse masked stored requisites.
- **N15 Cron runs in every API instance** with no cross-instance lock (`AccountAPI.cpp:431-433`); it is idempotent
  only through the "latest row is 60" filter, which isn't locked.
- **N16 Fiscal receipts:** deposits: card and wallets only (IBAN dropped, `DepositAPI.cpp:1796-1797`); withdrawals: all.
  Payload is `engine::api::fiscal::FiscalReceiptRequest` JSON on RabbitMQ.
- **N17 The card variant owns its own DB connection.** `PayplaceCardPp` and `PayplaceAppleGooglePayPp` take a new pool
  connection in their constructor and `PayplaceFactory` ignores the passed `db` for them (`Card.cpp:37-40`,
  `Factory.cpp:16-20`), so their writes commit independently of the caller's `TransactionGuard` (see B10).
- **N18 Name normalization** happens before sending (Payplace rejects malformed names) — keep `normalizeFullName`.
- **N19 Body storage:** callbacks are stored complete in both `request_to_payment_provider` and
  `payment_provider_response` (project rule, `docs/project-guidelines/05-transactions-payments-and-withdrawals.md:142`);
  `Generic.cpp:589-607` and PRM approve re-read `failure_reason`, `rrn`, `approval_code` from that stored JSON.
- **N20 The withdrawal fiscal path rejects payouts without `rrn`/`approval_code` strings** with deposit error codes
  (`PP.cpp:1040-1053`), so a processed card payout without them is never recorded.

## 8. Bugs and smells

| # | Where | What is wrong | Impact |
| --- | --- | --- | --- |
| B1 | `PP.cpp:1671` | `set_validate_certificates(false)` on every Payplace call | MITM can read Basic-auth credentials and forge responses (e.g. fake 201/hpp_url, fake capture result) |
| B2 | `PP.cpp:753,754,771`, `Card.cpp:160-162,181,214`, `PP.cpp:1124` | amounts/fees read as `int64` (`get<money_t>`, `value(…, money_t{0})`) **before** `× 100`; a JSON float `1234.5` becomes 1234 → 123400 | fractional hryvnias lost on credit, fee and decline rows (ledger-decision.md C2.8). If Payplace ever sends a string, `value()` throws → 500 |
| B3 | `TrxStatus.cpp:9-57` vs `PP.cpp:1024,1092` | `partially_processed` and `terminated` missing from `toString`/`fromString` | withdrawal callbacks with these statuses → 400; a terminated payout is never refunded to the player (money stuck in pending) |
| B4 | `DepositAPI.cpp:1797-1814` | for IBAN the Approved case has no `return`/`break` after skipping fiscal and falls into the Declined case | player gets a DepositDeclineByPp notification after being credited (C2.9) |
| B5 | `PP.cpp:576-585` vs `599-613` | `checkPersonDataMatch` runs unconditionally once before the `skip_cardholder_check` gate, then again inside it | the setting does nothing; the second call is redundant |
| B6 | `PP.cpp:959-962` | withdrawal webhook only rejects when latest type is 16; a repeated `process_failed`/`expired` runs `withdrawalCancel` again (no pending check, `BC.cpp:1258-1313`; `balance.pending_withdrawal` is a signed int, V1.010) | double refund on a duplicate delivery (C2.2); also a decline followed by a late `processed` → 500 loop |
| B7 | `PP.cpp:405-438`, `942-962`, `DepositAPI.cpp:1703+` | webhooks dedupe by reading the latest row without `FOR UPDATE` or any mutex; no unique key on `(uuid, type)` | concurrent duplicate callbacks can both pass and both credit/refund (C2.3) |
| B8 | `Card.cpp:184-205` vs `PP.cpp:426-438` | cron captures (HTTP) **then** writes row 61. If Payplace's `processed` callback is handled between the two, the order becomes 5 Approved, then 61 Authorized; the latest row is now 61, so a duplicate `processed` passes the guard | possible double credit; reports see "Authorized" as the final state |
| B9 | `Card.cpp:184-205` + `PP.cpp:79-87,113-166` | a card mismatch at the cron **voids** the hold and writes 57 NonVerifiedCard; `/private/deposit_approve` accepts 57 and credits the stored amount (rrn/approval code from the GET body may be present) | PRM can credit a deposit whose money was released back to the card |
| B10 | `PP.cpp:1394-1421`, `WithdrawalAPI.cpp:1518-1553`, `Factory.cpp:16-20` | card withdrawal runs on its own connection while the caller holds an open transaction with `FOR UPDATE` on the withdrawal row (`WithdrawalAPI.cpp:1724-1725`); the card's row/balance writes commit separately (and may wait on locks held by the caller) | lock waits/timeouts; partial commits if the caller later rolls back (C2.4) |
| B11 | `PP.cpp:1410-1412` | on `InternalErrorException` returns `json_t{ "error", "…" }` — an **array** `["error","…"]`, not an object | caller's `contains("error")` is false (`WithdrawalAPI.cpp:1495,1547`) → treats the failed payout as success: commits, notifies WithdrawalRequestApproveByPp and answers 200, although row 15 + refund were already written. Same array shape at `PP.cpp:349` (deposit, `catch(...)`) |
| B12 | `PP.cpp:426-438` | after approval every callback is rejected | `refunded`/`partially_refunded`/`charged_back` after credit never recorded; the house absorbs the loss (C2.10) |
| B13 | `PP.cpp:745-749` | no cases for `authorized`, `voided`, `authorize_failed`, `void_pending`, `charged_back`, `partially_charged_back` | 400 to Payplace for normal card-invoice transitions (possible retry storms, error-log noise) |
| B14 | `PP.cpp:719-733` + `Card.cpp:60-78` | a `verified`/`process_pending`/`authorize_pending`/`created` callback for a card deposit appends a row, so the latest row is no longer 60 | that deposit drops out of the cron: the hold is never captured or voided by us |
| B15 | `Card.cpp:255-256` | pending card deposits whose GET status is `expired`/`process_failed`/`created` are polled every tick forever (no age limit); one GET per pending deposit per 15 s, sequential | growing HTTP load, never-closed rows |
| B16 | `PP.cpp:559,566` | `body["included"]` and `included.at(0)["attributes"]` use `operator[]` on a **const** JSON | missing key = undefined behaviour (assert in debug) |
| B17 | `PP.cpp:504,497,403,771`; `Card.cpp:181` | `value(key, default)` throws `type_error` when the key is present with `null` (e.g. `resolution: null`, `fee: null`) | 500 on such callbacks; cron logs and retries forever |
| B18 | `PP.cpp:669-674` | on IBAN mismatch, `break` happens before `webhookCommentary = commentary` | the reason for holding an IBAN deposit is not saved in `transaction.commentary` |
| B19 | `DepositAPI.cpp:1759`, `WithdrawalAPI.cpp:2129` | signature compared with `!=` | timing side channel (low risk; use constant-time compare) |
| B20 | `PP.cpp:1576` + `PP.cpp:1435` | full card PAN sent and then stored in `transaction.request_to_payment_provider` | PCI-DSS: PAN at rest in plaintext |
| B21 | `WithdrawalAPI.cpp:2185-2189` | expired payout refunds (reason WithdrawalWebhookDeclineByPp) but notifies `WithdrawalWebhookQueueByPp` | client shows "queued" for a refunded withdrawal |
| B22 | `PP.cpp:1218-1232` + `BC.cpp:1327-1338` | webhook approve debits pending by `approval.amount + latest row fee` though the request put only the gross amount in pending | works only because Payplace fees are 0 in DB; a non-zero fee → "not enough money" → 500 |
| B23 | `PP.cpp:771-772`, `Card.cpp:181-182` | fee from Payplace (UAH) is put into the base-currency money config without conversion | wrong fee if base currency ≠ UAH (C2.6 mixed currencies) |
| B24 | `PP.cpp:1123-1178` | webhook `amount` is ignored except for its currency; `partially_processed` (if it parsed) would mark the full amount paid | partial payouts invisible |
| B25 | `PP.cpp:1375-1377` | missing traffic country throws `InternalErrorException` with `WithdrawalCurrencyConversionFailed` | misleading error code |
| B26 | `Card.cpp:297-305` | `stop()` calls `m_Task.get()` without `valid()` / try, and notifies without holding the mutex | possible lost wake-up (shutdown waits a full period); exception escape on shutdown |
| B27 | `Utils.h:11` vs `Utils.cpp:32` | doc says case-insensitive fallback, code uses case-sensitive `boost::contains` | commentary only |
| B28 | `PlayerData.cpp:2466` | `boost::to_lower_copy` doesn't lowercase Cyrillic UTF-8 | case-only differences in Ukrainian names count as mismatch |
| B29 | `Utils.cpp:47-52`, `PP.cpp:878-879` | the first `UA` + 27 digits in the purpose text is taken as the payer's IBAN | if the text contains our own/merchant IBAN first, the wrong IBAN is stored and later used for withdrawals |
| B30 | `BasePp.cpp:117` | `matchWithdrawalAndDepositCard` doesn't filter `archived_at` (the other checks do) | archived KYC cards still allow card withdrawals |
| B31 | `BC.cpp:3062-3063` | `substr(paymentAccount.size() - 4)` on an account shorter than 4 | `std::out_of_range` → 500 |
| B32 | `V1.351:64-67,87-90` | backfill `NOT EXISTS` checks `payment_account` across all players | a mask shared by two players is backfilled for only one |
| B33 | unused code | `PayplaceFlow::Verify`, `isFinal`, `deposit_description`, all `public_api_key`s, `JsonKeys` `sender_name`/`token`/`site`/`card_id`/`deposit`/`errors`/`payout_amount` | dead config and code; don't port |
| B34 | `Iban.cpp:8` | `PayplaceIbanPp` ctor drops `depositPageLanguages` (passes only `db`) | harmless (unused by Payplace) |

## 9. Draft typed contract (for YAML specs)

Notation: `T?` = `optional<T>`, `nullable` marked. Money is a decimal string on requests (`Amount2dp`, pattern
`^\d+\.\d{2}$`) and a JSON number on reads (`f64`, convert with decimal rounding — not truncation). One generated
client per credential set (4 Basic-auth pairs), same spec.

### 9.1 Enums

```yaml
PayplaceService: string_enum [mtb_uah_invoice, payment_card_uah, applepay_uah_hpp, googlepay_uah_hpp, payment_card_uah_hpp, mtb_uah]
PayplaceInvoiceType: string_enum [payment-invoices, payout-invoices]
PayplaceFlow: string_enum [verify, delayed_charge]
PayplaceAuthAction: string_enum [capture, void]          # path segment
PayplaceStatus: string_enum [created, expired, process_pending, processed, process_failed, refund_pending,
  partially_refunded, refunded, refund_failed, charged_back, partially_charged_back, verified, verify_failed,
  authorize_pending, authorized, authorize_failed, void_pending, voided, partially_processed, terminated]
PayplaceFailureReason: string_enum [unknown, limit_customer_number_day, limit_customer_sum_month,
  limit_card_sum_month, limit_card_number_day, customer_data_empty, foreign_card, visa_blocked]   # read leniently: unknown → unknown
PayplaceResolution: string_enum [ok, antifraud_error, card_status_is_restricted_for_provider, client_auth_failed,
  customer_is_blocked, card_expired, declined_error, duplicated_transaction, expired, functionality_is_not_permitted,
  gateway_internal_error, general_fatal_error, insufficient_funds, invalid_amount, invalid_card, invalid_card_status,
  invalid_details, issuer_unavailable, limit_violation, lost_or_stolen_card, processing_error, provider_fatal_error,
  routing_error, timeout, blocked_by_firewall, auth_3ds_required, auth_otp_required, auth_fatal_error,
  card_3ds_enrolled, card_blocked_by_invalid_pin, card_lost, card_not_3ds_enrolled, card_restricted,
  card_restricted_by_acquirer, invalid_card_type, card_verification_failed, general_decline, invalid_3ds_code,
  invalid_cvv, ACCESS_DENIED, INVALID_CREDENTIALS, INVALID_PAN, INVALID_REQUEST, TRANSACTION_NOT_FOUND,
  card_is_lost, card_is_stolen, card_status_is_restricted, card_usage_frequency_limit_violation, fatal_card_expired,
  fatal_timeout, issuer_decline, pin_tries_limit_was_reached, provider_error, fatal_issuer_unavailable,
  invalid_account, INVALID_TOKEN, error, invalid_expire_date]       # read leniently: unknown → no resolution
PayplaceCardNetwork: string, compared case-insensitively to "visa" / "mastercard"
```

Status, resolution and failure reason must be read leniently (an unknown value must not fail the whole callback):
model them as `string` on the wire and map in code, or confirm the full value list with Payplace.

### 9.2 Operations (client)

| Operation | Method | Path | Auth | Request | 2xx response |
| --- | --- | --- | --- | --- | --- |
| `createPaymentInvoice` | POST | `/payment-invoices` | Basic (payin creds of the variant) | `PaymentInvoiceCreate` | `201: PaymentInvoiceEnvelope` |
| `getPaymentInvoice` | GET | `/payment-invoices/{id}` | Basic (payin) | path `id: string` | `200: PaymentInvoiceEnvelope` (code also accepts a one-element array) |
| `capturePaymentInvoice` | POST | `/payment-invoices/{id}/capture` | Basic (payin) | `InvoiceRef` | `200` (body ignored) |
| `voidPaymentInvoice` | POST | `/payment-invoices/{id}/void` | Basic (payin) | `InvoiceRef` | `200` (body ignored) |
| `createPayoutInvoice` | POST | `/payout-invoices` | Basic (payout creds of the variant) | `PayoutInvoiceCreate` | `201: PayoutInvoiceEnvelope` |

Timeout 10 s, no retries (today). Any other status is a failure whose body is kept verbatim for the transaction row.

### 9.3 Operations (callbacks we serve)

| Operation | Method | Path (new service picks its own) | Headers | Body | Response |
| --- | --- | --- | --- | --- | --- |
| `paymentInvoiceCallback` | POST | `payplace/deposit_webhook` | `x-signature: string` (base64 SHA1) | `PaymentInvoiceCallback` (verify signature on raw bytes first) | `200: none`; `400: json::Error` |
| `payoutInvoiceCallback` | POST | `payplace/withdrawal_webhook` | `x-signature` | `PayoutInvoiceCallback` | `200: {}`; `400: json::Error` |

### 9.4 Models

```yaml
InvoiceRef:                       # capture / void body
  data: { id: string, type: PayplaceInvoiceType (const payment-invoices) }

PaymentInvoiceCreate:
  data:
    type: PayplaceInvoiceType     # const payment-invoices
    attributes: PaymentInvoiceCreateAttributes
PaymentInvoiceCreateAttributes:
  amount: Amount2dp               # string, major units
  currency: string                # ISO 4217 letters, "UAH"
  service: PayplaceService        # one of the four payin services
  reference_id: uuid              # our transaction uuid
  return_url: string
  callback_url: string
  test_mode: bool
  flow: optional<PayplaceFlow>    # delayed_charge for card
  gateway_options: optional<GatewayOptions>
  customer: PayplaceCustomerIn
  metadata: { purpose: string }
GatewayOptions: { cardgate: { tokenize: bool } }
PayplaceCustomerIn:
  reference_id: string            # player id, decimal
  name: string                    # normalized "Last First Middle"
  individual_tax_id: string       # 10 digits in practice

PaymentInvoiceEnvelope:           # create 201 / GET 200
  data:
    id: string                    # Payplace invoice id
    type: string
    attributes: PaymentInvoiceAttributes
PaymentInvoiceAttributes:         # all optional on read unless noted
  hpp_url: optional<string>       # required after create
  status: optional<string>        # PayplaceStatus, lenient
  resolution: optional<string> (nullable)
  failure_reason: optional<string> (nullable)
  reference_id: optional<string>
  amount: optional<f64>
  processed_amount: optional<f64> (nullable)
  currency: optional<string>
  fee: optional<f64> (nullable)
  rrn: optional<string> (nullable)
  approval_code: optional<string> (nullable)
  payload: optional<PaymentPayload> (nullable)
PaymentPayload:
  payment_card: optional<PaymentCard> (nullable)      # card, Apple/Google Pay
  sender_iban: optional<string> (nullable)            # IBAN
  sender_identifycode: optional<string> (nullable)    # IBAN, payer tax id
  sender_name: optional<string> (nullable)            # IBAN (unused today)
  platpurpose: optional<string> (nullable)            # IBAN, purpose text
PaymentCard:
  mask: optional<string> (nullable)                   # "512381******0000"
  network: optional<string> (nullable)                # visa | mastercard, any case
  issuer_name: optional<string> (nullable)
  issuer_country: optional<string> (nullable)

PaymentInvoiceCallback:
  data:
    id: string
    type: string                  # payment-invoices
    attributes: PaymentInvoiceAttributes   # reference_id and status required in practice
    relationships:
      payment-service: { data: { type: string, id: string } }   # PayplaceService
  included: optional<array<IncludedCustomer>>
IncludedCustomer:
  type: string                    # "customers"
  id: string
  attributes:
    reference_id: optional<string>
    name: optional<string> (nullable)
    individual_tax_id: optional<string> (nullable)

PayoutInvoiceCreate:
  data:
    type: PayplaceInvoiceType     # const payout-invoices
    attributes: PayoutInvoiceCreateAttributes
PayoutInvoiceCreateAttributes:
  service: PayplaceService        # payment_card_uah | mtb_uah
  amount: Amount2dp               # net of fee and country tax
  currency: string
  reference_id: uuid
  callback_url: string
  test_mode: bool
  customer: PayplaceCustomerIn
  metadata: { purpose: string, tax: optional<string> }    # tax "0" for IBAN
  fields: { iban: optional<string>, card_number: optional<string> }   # exactly one
  description: optional<string>   # IBAN: payout purpose
  options: optional<{ allow_partially: bool, auto_process: bool }>    # IBAN: false, true

PayoutInvoiceEnvelope:
  data: { id: string, type: string, attributes: optional<json> }      # attributes must exist

PayoutInvoiceCallback:
  data:
    id: string
    type: string                  # payout-invoices
    attributes:
      reference_id: string
      status: string              # PayplaceStatus, lenient
      resolution: optional<string> (nullable)
      amount: optional<f64>
      payout_amount: optional<f64>
      currency: optional<string>
      fee: optional<f64> (nullable)
      processed_amount: optional<f64> (nullable)
      failure_reason: optional<string> (nullable)
      fields: optional<{ card_number: optional<string>, iban: optional<string> }>   # masked
      payload: optional<{ payment_card: optional<PaymentCard> }>
      payouts: optional<array<PayoutItem>>
      metadata: optional<{ tax: optional<string>, purpose: optional<string> }>
      created: optional<i64>      # unix seconds
      updated: optional<i64>
      failed: optional<i64> (nullable)
      processed: optional<i64> (nullable)
    relationships:
      payout-service: { data: { type: string, id: string } }    # payment_card_uah | mtb_uah
  included: optional<array<IncludedCustomer>>
PayoutItem:
  rrn: string
  approval_code: string
  amount: string                  # decimal, 2 dp
  currency: string
```

Field names with `-` (`payment-service`, `payout-service`, `payment-invoices`) are wire names; the spec will need
a wire-name mapping for them.
