# Payplay — source notes

Read from `services/account_service` (old code) on 2026-12-14. These notes replace reading the code.

Paths are relative to `services/account_service/api/`. Short names:

| Short | Path |
| --- | --- |
| `PP.cpp` / `PP.h` | `src/api/endpoints/deposit/payplay/PayplayPp.cpp`, `include/api/endpoints/deposit/payplay/PayplayPp.h` |
| `Status.cpp` / `.h` | `src/…/payplay/PayplayTrxStatus.cpp`, `include/…/payplay/PayplayTrxStatus.h` |
| `Bodies.h` | `include/api/endpoints/deposit/PaymentProviderBodies.h` |
| `DepositAPI.cpp`, `WithdrawalAPI.cpp` | `src/api/endpoints/deposit/…` |
| `BasePp.cpp` | `src/api/endpoints/deposit/BasePp.cpp` |
| `Tests` | `tests/src/tests/PayplayPpTests.cpp` |

Payplay is a crypto processor: deposits are a hosted "crypto top-up" page priced in USD and paid in crypto;
payouts are USDT on TRC20. `PayplayPp` implements `IPaymentProvider` directly (not `BasePp`, `PP.h:12`), calling
the static `BasePp::calculateFee`.

---

## 1. Identity

| Item | Value | Source |
| --- | --- | --- |
| Enum | `PaymentProvider::Payplay = 16`, string `"Payplay"` | `engine/include/engine/api/PaymentProvider.h:27`, `engine/src/PaymentProvider.cpp:40,70` |
| Currency added | `currency(12,'USDT','₮')`; `currency.code` widened to `varchar(4)` | `migrations/V1.297__add_payplay_payment_provider .sql:1-2` (note the **space** in the file name) |
| DB row | `payment_provider(16,'Payplay', currency=12 USDT, deposit_fee_ratio=0.009, deposit_fee_funds=0, withdrawal_fee_ratio=0, withdrawal_fee_funds=100, logo='')` | same file `:4-5` |
| Hints | `(16, USDT)`: min 500, max 999999999, default 500, hints `[]`, steps `[1000]`, max withdrawal 999999999, default 1000; `(16, USD)`: min 600, max 999999999, **default 500** (below min), hints `[600,1000,2500,5000,10000,20000]`, steps `[2000]`, default withdrawal 2000, withdrawal hints `[2000,3000,5000,7500,10000,20000]` | `:7-23` |
| QA source | `player_source_type(14,'PayplayQA')` | `:25` |
| Same migration also | archives `InternalCrypto`; sets `Internal.withdrawal_fee_ratio = 0` (not ours) | `:27-28` |
| Deposit currency | **USD**, hard-coded (`PP.cpp:131`); must be in the hint currencies | |
| Withdrawal currency | **USDT**, hard-coded (`PP.cpp:682`); must be in the hint currencies | |
| Network | **TRC20** only, hard-coded (`PP.cpp:52,892`) | |
| Deposit / withdrawal | both | |
| Wiring | deposit `DepositAPI.cpp:197,443-446`; withdrawal `WithdrawalAPI.cpp:1423-1464`; webhooks `AccountAPI.cpp:1151,1175`, handlers `DepositAPI.cpp:1632-1701`, `WithdrawalAPI.cpp:2011-2087` |
| Ledger doc | listed as "callback-only webhook" (`docs/project-guidelines/05-transactions-payments-and-withdrawals.md:142`) | |

USD→USDT is 1:1 by special case: "exchange rates io API does not know about USDT… USDT is considered as USD"
(`ExchangeCalculator.cpp:147-152`). USDT→USD goes through the generic rate lookup.

---

## 2. Outgoing calls

Common (`prepareRequest`, `PP.cpp:964-972`): `POST`, headers `Authorization: Bearer <payments.payplay.api_key>`,
`Content-Type: application/json`, body `json_t::dump()` (compact, keys alphabetical). TLS certificate validation
**disabled** (`PP.cpp:837,896`). No timeout set (cpprest default 30 s). No retries. Success = HTTP **200 only**
(`PP.cpp:851,913`).

URL = setting `base_url` + `boost::format(<path setting>) % slug` (`PP.cpp:840-841,899-901`). Base default env
`https://api.payplay.io` (`scripts/set_default_env_variables.py:245`); `slug` is the merchant identifier
(`payments.payplay.slug`).

### 2.1 Create crypto top-up (deposit) — `POST {base}/private-api/crypto-topups/{slug}`

Path setting `deposit_url` = `/private-api/crypto-topups/%1%` (`config.local.template:423`). Built in
`createCryptoTopupDeposit` (`PP.cpp:827-882`).

| Field | Type | Value |
| --- | --- | --- |
| `amount` | string | `"%.2f"` of `totalCents / 100.0` — USD major units, 2 decimals (`PP.cpp:830`) |
| `currency` | string | `"USD"` (`PP.cpp:831`) |
| `external_order_id` | string | our transaction uuid (`PP.cpp:832`) |
| `successful_link` | string | setting `result_url` + uuid (`PP.cpp:833`) |
| `failure_link` | string | same as `successful_link` (`PP.cpp:834`) |

No callback URL is sent: the webhook URL is configured on Payplay's side. Settings `deposit_webhook_url` and
`deposit_description` exist but are **unused** (zero callers).

Amount (`PP.cpp:124-147`):
1. `converted = fromBaseCurToPaymentCur(requestedUsd, USD)` → identity.
2. `fee = calculateFee(converted, isDeposit=true, Payplay)` = `ceil(x/(1-0.009) - x)`; the flat `deposit_fee_funds` is skipped for Payplay (`BasePp.cpp:73-78`).
3. `total = converted + fee` → `amount`.

Response (`PP.cpp:844-881`):
- Parsed as JSON; non-200 → `BadRequestException(DepositPreparationFailed, "response code…")`, re-thrown as `InternalErrorException(DepositPreparationFailed, "Payplay deposit preparation error", {"response": what(), "request": body})`.
- Must contain `order` object, else `BadRequestException(DepositPreparationFailed, "missing 'order' wrapped object!…")`; must contain `order.acquiring_url`, else `"no redirect url retrieved!"` (these two are thrown **outside** the try).
- Read: `order.acquiring_url` (string, redirect for the player, `PP.cpp:250`), `order.order_number` (string, stored as `external_transaction_id`, `PP.cpp:236`).

### 2.2 Create withdrawal — `POST {base}/private-api/{slug}/withdrawal`

Path setting `withdrawal_url` = `/private-api/%1%/withdrawal` (`config.local.template:428`). Built in
`createWithdrawalTransaction` (`PP.cpp:884-938`).

| Field | Type | Value |
| --- | --- | --- |
| `amount` | string | `"%.2f"` of `totalCents / 100.0` (USDT major units) |
| `currency` | string | `"USDT"` |
| `wallet` | string | player's `crypto_wallet` from the withdrawal request (`WithdrawalParameters::getCryptoWallet`) |
| `network` | string | `"TRC20"` |
| `external_id` | string | our transaction uuid |

The request body (with the wallet) is logged at INFO (`PP.cpp:907`).

Amount (`PP.cpp:724-769`): `funds` = amount of the original withdrawal-request row (USD) →
`converted = fromBaseCurToPaymentCur(funds, USDT)` (1:1) → `fee = calculateFee(converted, isDeposit=false)` =
`ceil(x - x/(1+0))` = 0, flat `withdrawal_fee_funds` (100 = 1 USDT) **skipped** for Payplay — "Payplay's crypto
net fee is substracted already… passing 20 USDT… 19 USDT are received" (`BasePp.cpp:73-75`) → `total = converted`.

Response: non-200 → as above with `WithdrawalPreparationFailed` (the inner `BadRequestException` uses a deposit
code, `PP.cpp:915-917`). Must contain a non-empty `transactions` array, else
`BadRequestException(DepositPreparationFailed, "missing 'transactions' data!…")` (`PP.cpp:931-935`). Read
`transactions[0].id` (string) → `external_transaction_id` (`PP.cpp:796-810`).

### 2.3 No other calls

No status query / polling endpoint is used.

---

## 3. Incoming webhooks

### 3.1 Routes

| Webhook | Route | Validator | Handler |
| --- | --- | --- | --- |
| Deposit | `POST /public/payplay/deposit_webhook` (`AccountAPI.cpp:1151`) | `OrderedBodyValidator`: body parsed with `ordered_json_t::parse` (key order kept); invalid JSON → 400 (`AccountAPI.cpp:534-555`) | `DepositAPI.cpp:1632` → `PP.cpp:254-454` |
| Withdrawal | `POST /public/payplay/withdrawal_webhook` (`AccountAPI.cpp:1175`) | same | `WithdrawalAPI.cpp:2011` → `PP.cpp:456-661` |

### 3.2 Signature verification (`checkPayplaySignature` / `createPayplaySignature`, `PP.cpp:940-962`)

1. Body must contain `transaction`, else 400 (`PP.cpp:256-259, 458-461`).
2. Header `Signature` (raw header lookup; missing → 400 "could not extract 'Signature'", `PP.cpp:261-265`).
3. Message = the parsed `ordered_json` **re-serialized** with `dump()` (compact: no spaces, keys in received order, non-ASCII as raw UTF-8, numbers re-formatted by nlohmann), then every `/` replaced by `\/` (PHP `json_encode` style) (`PP.cpp:952-959`).
4. Key = setting `deposit_webhook_api_key` (deposit) or `withdrawal_webhook_api_key` (withdrawal) — two different secrets.
5. `HMAC-SHA256(key, message)` → **lowercase hex**, 64 chars (`OpenSSLTools.cpp:308-331`).
6. Compare with the header using `==` (exact, case-sensitive, not constant-time). Mismatch → 400 "failed signature check". Empty payload → 400 (`PP.cpp:947-950`).

The test pins one vector (`Tests:9-48`): a deposit callback with 27 transaction fields and
`event_type = "transaction::was_final_exchange"`, a test key, and the expected hex. Port it as a fixture (take the
key from the test file; do not copy it into docs).

### 3.3 Deposit webhook payload (fields used)

| Path | Type | Use |
| --- | --- | --- |
| `transaction.external_order_id` | string | our uuid (`PP.cpp:273`) |
| `transaction.order_id` | string | stored as `external_transaction_id` (`PP.cpp:314`) |
| `transaction.status` | string | 3.5 |
| `transaction.external_currencies[]` | array of `{currency: string, amount: string}` | the entry whose `currency` equals the **currency of our latest row** (USD) gives the paid fiat amount (`PP.cpp:394-410`) |

Other fields seen in the test payload (not read): `id, currency, visible_ticker, value, is_internal, type,
hash, created_at, completed_at, fee_amount, merchant_fee_amount, fee_currency, fee_currency_visible_ticker,
is_min_fee_applied, decline_reason, stock_orders, received_after_conversion, received_amount,
received_currency, received_total, transaction_received_total, external_id, comment`; top-level `event_type`.

### 3.4 Deposit processing (`PP.cpp:273-454`)

1. Latest `transaction` row by uuid (`ORDER BY id DESC LIMIT 1`) + sub-select `a` = fee of the `DepositLinkGeneratedByPaymentProvider` row.
2. No row → 400 `DepositNoTransactionUuid`; latest is `DepositWebhookApprovedByPaymentProvider` → 400 `DepositAlreadyFinished`; latest is the link row and `a` NULL → 500.
3. Status mapping (3.5). Unknown → 400.
4. `currency = latestRow.currency_id` (USD); find the matching `external_currencies` entry, else 400 `FundsInvalidCurrency` "No correct fiat currency provided among 'external_currency'".
5. `amount = (money_t)(lexical_cast<double>(entry.amount) * 100)` — truncation; `amount` must be a JSON **string** (a number throws → 500). "amount already calculated with fee" (`PP.cpp:409`).
6. `baseCurrFunds = fromPaymentCurToBaseCur({RealMoney, currency}, amount)` (identity for USD). "Player should receive exactly paid amount on webhook approval" (`PP.cpp:422`): **delta = paid amount**, fee column = link fee `a` (recorded, not deducted).
7. Row: request and response columns both = `body.dump()` (`formPaymentProviderBodies`, `Bodies.h:15-19`).
8. Returns `{transaction_type, player_id, transaction_uuid, delta}`.

### 3.5 Status mapping (`Status.h:8-17`, `Status.cpp:9-27`)

Payplay statuses (strings, upper case): `INIT, OPEN, COMPLETE, DECLINED, PENDING_WITHDRAWAL`. Our ordinals
1..5; `isFinal`: COMPLETE, DECLINED. "DECLINED: applicable only for withdrawal (topup has no declination status)".

Deposit (`PP.cpp:356-392`; handler `DepositAPI.cpp:1653-1687`):

| Payplay | Our `TransactionType` | `UpdateBalanceReason` | Effect | Answer |
| --- | --- | --- | --- | --- |
| `COMPLETE` | `DepositWebhookApprovedByPaymentProvider` | `DepositApproveByPp` | **credit** paid amount | 200; notify approve + bonuses |
| `INIT` | `DepositWebhookAwaitFiatSent` | `DepositQueueByPp` | row | 200 |
| `OPEN` | `DepositWebhookAwaitFiatReceived` | `DepositQueueByPp` | row | 200 |
| `DECLINED`, `PENDING_WITHDRAWAL` | — | — | none | 400 `IncorrectDepositWebhookStatus` |
| other / missing | — | — | none | 400 |

There is no deposit decline/expiry path: an abandoned top-up stays at its last state.

Withdrawal (`PP.cpp:507-541`; handler `WithdrawalAPI.cpp:2030-2065`):

| Payplay | Our `TransactionType` | `UpdateBalanceReason` | Effect (`BalanceController.cpp`) | Answer |
| --- | --- | --- | --- | --- |
| `COMPLETE` | `WithdrawalWebhookApprovedByPaymentProvider` | `WithdrawalApproveByPp` | pending −(amount + fee) (`:1315-1367`) | 200 `null`; notify |
| `DECLINED` | `WithdrawalWebhookDeclinedByPaymentProvider` | `WithdrawalWebhookDeclineByPp` | `withdrawalCancel`: balance +amount, pending −amount (`:1258-1313`) | 200; notify |
| `PENDING_WITHDRAWAL` | `WithdrawalWebhookQueuedByPaymentProvider` | `WithdrawalWebhookQueueByPp` | row | 200; notify |
| `INIT`, `OPEN` | — | — | none | 400 `IncorrectWithdrawalWebhookStatus` |
| other / missing | — | — | none | 400 |

### 3.6 Withdrawal webhook payload and processing (`PP.cpp:456-661`)

| Path | Type | Use |
| --- | --- | --- |
| `transaction.external_id` | string | our uuid (`PP.cpp:475`) |
| `transaction.status` | string | table above |
| `transaction.order` | string | stored as `external_transaction_id` (`PP.cpp:543`); if present but not a string → 500 |
| `transaction.value` | string decimal | amount (`PP.cpp:544`), `×100` truncated |

1. Latest row by uuid; none → 400 `WithdrawalNoTransactionUuid`; latest is `WithdrawalWebhookApprovedByPaymentProvider` → 400 `WithdrawalAlreadyFinished`.
2. `getLatestWithdrawalApprovalAmounts(uuid)` (PRM / risk-manager approval row) → none → 500 `WithdrawalInsufficientData`.
3. `funds = {latestRow.currency (USD), value×100}` → `fromPaymentCurToBaseCur` — used **only** for the conversion-failure check and money config.
4. Row: delta = `withdrawalApproval.amount` (USD), **fee = latest row's `fee`** (not `withdrawalApproval.fee`), request = response = `body.dump()`.
5. Returns `{transaction_type, player_id, transaction_uuid}`. Empty → handler 500.

### 3.7 Response we return

200 with empty body (deposit) or `null` (withdrawal), `Content-Type: application/json`. `BadRequestException` →
400; deposit handler sends the message as a JSON string, withdrawal handler sends `error.json()`;
`InternalErrorException` → 500 (withdrawal: detailed JSON; deposit: generic). A duplicate COMPLETE answers 400.

---

## 4. Polling / status checks

None.

---

## 5. Balance / DB effects

Positional `TransactionParams`: type, fee, countryTax, pp, playerPaymentMethodId, uuid, externalId, request,
response, transactionId, cardHolderName, phoneNumber, cryptoWallet, pix, documentId (`TransactionParams.h:15-31`).

### Deposit

| Step | Row type / reason | Delta | fee | Other | Source |
| --- | --- | --- | --- | --- | --- |
| Client request | `DepositRequestedByPlayer` / `DepositLinkGenerationByPp` | requested USD | | request = client body | `DepositAPI.cpp:383-391` |
| FX fails (any of 3) | `DepositCurrencyConversionFailed` / `DepositCurrencyConversionFail` | requested / fee funds | | request = client body, response = error; then `InternalErrorException` | `PP.cpp:89-163` |
| Payplay non-200 / transport | `DepositLinkGenerationByPaymentProviderFailed` / `DepositRequestByPlayerFail` | requested USD | fee USD | request body, response body or error text | `PP.cpp:165-219` |
| Missing `order`/`acquiring_url` | re-thrown; `DepositAPI` writes `DepositLinkGenerationByPaymentProviderFailed`, 500 | | | | `PP.cpp:205-208`, `DepositAPI.cpp:512-537` |
| Link created | `DepositLinkGeneratedByPaymentProvider` / `DepositLinkGenerationByPp` | requested USD | fee USD | external id = `order.order_number`, request/response bodies | `PP.cpp:225-248` |
| Webhook | table 3.5 | paid USD | link fee | external id = `order_id`, request = response = callback | `PP.cpp:426-448` |
| Webhook FX fails | `DepositCurrencyConversionFailed` | paid funds | | | `PP.cpp:321-354,413-420` |

Client answer on success: `{"url": order.acquiring_url, "transaction_uuid": uuid}`.

### Withdrawal (from `finalizeWithdrawalApproval`)

| Step | Row type / reason | Delta | fee | Effect | Source |
| --- | --- | --- | --- | --- | --- |
| FX USD→USDT fails | `WithdrawalConversionToPaymentProviderCurrencyFailed` / `WithdrawalCurrencyToPpCurrencyConversionFail` | funds | | refund (`withdrawalCancel`); pix/documentId columns filled | `PP.cpp:689-730` |
| Payplay rejects | `WithdrawalRequestDeclinedByPaymentProvider` / `WithdrawalRequestDeclineByPp` | funds (USD) | | refund; cryptoWallet, documentId | `PP.cpp:732-790` |
| Accepted | `WithdrawalRequestApprovedByPaymentProvider` / `WithdrawalRequestApproveByPp` | funds (**USD**, unconverted) | fee (0) | row; caller commits, notifies | `PP.cpp:799-824`, `WithdrawalAPI.cpp:1441-1463` |
| Webhook | table 3.5 | approval amount | latest row fee | per table | `PP.cpp:599-660` |

Success answer: `{"withdrawal_info": "withdrawal requested succesfully"}`.

---

## 6. Settings (`payments.payplay.*`, `Settings.cpp:572-583`, template `config.local.template:419-431`)

| Key | Meaning | Used |
| --- | --- | --- |
| `api_key` | **secret**, `Authorization: Bearer` | `PP.cpp:968` |
| `base_url` | API base | `PP.cpp:840,899` |
| `slug` | merchant id, substituted into paths | `PP.cpp:841,901` |
| `deposit_url` | path template `/private-api/crypto-topups/%1%` | `PP.cpp:841` |
| `withdrawal_url` | path template `/private-api/%1%/withdrawal` | `PP.cpp:900` |
| `result_url` | return URL prefix | `PP.cpp:833-834` |
| `deposit_webhook_api_key` | **secret**, deposit webhook HMAC key | `PP.cpp:268` |
| `withdrawal_webhook_api_key` | **secret**, withdrawal webhook HMAC key | `PP.cpp:470` |
| `deposit_description` | unused | — |
| `deposit_webhook_url` | unused (configured at Payplay) | — |
| `withdrawal_webhook_url` | unused | — |

---

## 7. Nuances

1. Amounts to Payplay are decimal **strings** with 2 decimals; webhook amounts are decimal strings parsed via `double` and truncated to cents.
2. Deposit is priced in USD; the credit is the paid USD amount from `external_currencies[currency == "USD"]`, not the requested amount and not the crypto `value`.
3. USD↔USDT treated 1:1 going out (`ExchangeCalculator.cpp:149-152`).
4. Deposit fee 0.9% gross-up added on top; payout fee is 0 (Payplay deducts its network fee from the sent USDT).
5. `calculateFee` special-cases Payplay by enum to skip the flat fee (`BasePp.cpp:75`) — a provider rule hidden in shared code.
6. Signature is over **our re-serialization**, not the raw bytes: field order preserved by `ordered_json`, `/` escaped as `\/`. A port must either keep the raw body and replicate exactly Payplay's encoder, or re-serialize the same way.
7. Two webhook keys (deposit, withdrawal) and a third API key.
8. Withdrawal network is always TRC20; the wallet is not validated here.
9. Uuid field names differ: deposit `external_order_id`, withdrawal `external_id`; external ids: deposit link `order.order_number`, deposit webhook `transaction.order_id`, payout `transactions[0].id`, payout webhook `transaction.order`.
10. `successful_link` and `failure_link` are the same URL.
11. Payout webhook `fee` comes from the latest row (USDT-denominated fee of the request-approved row), unlike 4bill which uses the approval row's fee.
12. Duplicate COMPLETE answers 400.

---

## 8. Bugs and smells

| # | Where | What | Impact |
| --- | --- | --- | --- |
| 1 | `PP.cpp:783-785` | Error return `json_t{ "error", "<text>" }` is a JSON **array**. | `WithdrawalAPI.cpp:1443` `.contains("error")` is false → failed payout committed, notified as `WithdrawalRequestApproveByPp`, 200 — while `withdrawalCreationFail` (`PP.cpp:781`) already refunded. |
| 2 | `PP.cpp:222` | Same array bug in deposit `catch (...)`. | `DepositAPI.cpp:202` misses the error, then `.value("url")` on an array throws → 500 (no failed row from the PP). |
| 3 | `PP.cpp:496-499` | Only "latest is Approved" is guarded. A repeated `DECLINED` re-runs `withdrawalCancel`. | **Double refund** (no pending check in `withdrawalCancel`). |
| 4 | `PP.cpp:302-306` | No row lock; concurrent COMPLETE callbacks. | Double credit. |
| 5 | `PP.cpp:837,896` | TLS validation disabled. | MITM on payouts (wallet substitution in responses is not possible, but status/redirect spoofing is). |
| 6 | `PP.cpp:955-959` | Signature over re-serialized JSON. | Any difference from Payplay's encoder (`\uXXXX` escapes, float formatting like `9.910000`→`9.91`, key duplicates) fails verification. |
| 7 | `PP.cpp:942` | Non-constant-time compare. | Low. |
| 8 | `PP.cpp:410, 544` | `double*100` truncation. | Cent loss (`"10.29"` → 1028). |
| 9 | `PP.cpp:548` vs `PP.cpp:501-505` | Fee from latest row instead of `withdrawalApproval.fee`. | Pending reduced by a fee in another basis; inconsistent with 4bill. |
| 10 | `PP.cpp:819` | Request-approved row stores `funds` (USD) where 4bill stores converted funds. | Rows across providers not comparable. |
| 11 | `PP.cpp:915-917, 933` | Withdrawal errors use `DepositErrorCode::DepositPreparationFailed`. | Wrong error domain. |
| 12 | `PP.cpp:538-539` | Unknown withdrawal status passed as `data` (enum → int), message lacks it. | Poor diagnostics. |
| 13 | `PP.cpp:907` | Payout request (wallet) logged at INFO. | PII in logs. |
| 14 | `PP.cpp:599-660` | Approved and non-approved branches identical except return. | Duplication. |
| 15 | `PP.cpp:394-406` | Webhook currency = latest row's currency; if that row isn't USD, no entry matches → 400. | Fragile. |
| 16 | `PP.cpp:543` | `value<std::string>("order")` throws if `order` is an object or null. | 500 on such payloads. |
| 17 | `Settings.cpp:575,577,582` | `deposit_description`, `deposit_webhook_url`, `withdrawal_webhook_url` required but unused. | Dead config. |
| 18 | `V1.297…:23` | USD hint `default_deposit = 500` below `min_deposit = 600`. | UI default invalid. |
| 19 | `V1.297…` file name | Contains a space before `.sql`. | Tooling hazard. |
| 20 | No deposit decline/expiry | Top-ups never leave INIT/OPEN on our side unless COMPLETE. | Stale pending deposits. |

---

## 9. Draft typed contract (for YAML specs)

### Enums

```yaml
PayplayTransactionStatus: string_enum
  [INIT, OPEN, COMPLETE, DECLINED, PENDING_WITHDRAWAL]
PayplayNetwork: string_enum
  [TRC20]
```

### Operation `createCryptoTopup` — `POST /private-api/crypto-topups/{slug}`

Headers: `Authorization` (`Bearer <api_key>`). `query: {slug: string}`. `body: json::PayplayTopupRequest`.

| Field | Type |
| --- | --- |
| `amount` | string, pattern `^\d+\.\d{2}$` |
| `currency` | string (`USD`) |
| `external_order_id` | uuid |
| `successful_link` | string (URL) |
| `failure_link` | string (URL) |

Response `200: json::PayplayTopupResponse`: `order: { acquiring_url: string, order_number: string, … }`.

### Operation `createWithdrawal` — `POST /private-api/{slug}/withdrawal`

`body: json::PayplayWithdrawalRequest`:

| Field | Type |
| --- | --- |
| `amount` | string decimal |
| `currency` | string (`USDT`) |
| `wallet` | string |
| `network` | `PayplayNetwork` |
| `external_id` | uuid |

Response `200: json::PayplayWithdrawalResponse`: `transactions: array<{ id: string, … }>` (minItems 1).

### Callback `depositNotification` — `POST /payplay/deposit_webhook`

Headers: `Signature` (64 lowercase hex). Body `json::PayplayCallback` — **keep the raw body** for HMAC.

`PayplayCallback`: `event_type: optional<string>`, `transaction: PayplayCallbackTransaction`.

`PayplayCallbackTransaction` (fields seen; all nullable unless noted):

| Field | Type |
| --- | --- |
| `id` | string |
| `order_id` | nullable string |
| `order` | optional nullable string (withdrawal) |
| `external_order_id` | nullable uuid (deposit) |
| `external_id` | nullable uuid (withdrawal) |
| `currency` | string |
| `value` | string decimal |
| `type` | string (`DEPOSIT`, …) |
| `status` | `PayplayTransactionStatus` |
| `is_internal` | bool |
| `hash` | string |
| `created_at`, `completed_at` | string (`YYYY-MM-DD HH:MM:SS`) |
| `fee_amount` | nullable string decimal |
| `merchant_fee_amount` | nullable string |
| `fee_currency` | string |
| `is_min_fee_applied` | bool |
| `decline_reason` | nullable string |
| `stock_orders` | array<json> |
| `external_currencies` | array<`{currency: string, amount: string}`> |
| `received_after_conversion`, `received_amount` | nullable string |
| `received_currency` | string |
| `received_total`, `transaction_received_total` | string decimal |
| `visible_ticker`, `fee_currency_visible_ticker`, `comment` | nullable string |

Responses: `200: none`, `400: json::Error`.

### Callback `withdrawalNotification` — `POST /payplay/withdrawal_webhook`

Same shape and signature scheme, keyed with `withdrawal_webhook_api_key`; uses `external_id`, `status`, `order`,
`value`.
