# FourBill (4bill) — source notes: base, Pix, MercadoPago

Read from `services/account_service` (old code) on 2026-12-14. These notes replace reading the code.

Paths are relative to `services/account_service/api/`. Short names:

| Short | Path |
| --- | --- |
| `FB.cpp` / `FB.h` | `src/api/endpoints/deposit/fourbill/FourBillPp.cpp`, `include/api/endpoints/deposit/fourbill/FourBillPp.h` |
| `Pix.cpp` | `src/api/endpoints/deposit/fourbill/FourBillPixPp.cpp` |
| `MP.cpp` | `src/api/endpoints/deposit/fourbill/FourBillMercadoPagoPp.cpp` |
| `Status.cpp` / `.h` | `src/…/fourbill/FourBillPpStatus.cpp`, `include/…/fourbill/FourBillPpStatus.h` |
| `Factory.cpp` | `src/…/fourbill/FourBillFactory.cpp` |
| `Keys.cpp` | `src/api/JsonKeys.cpp` (namespace `fourbill`, lines 654-830) |
| `DepositAPI.cpp`, `WithdrawalAPI.cpp` | `src/api/endpoints/deposit/…` |
| `BasePp.cpp` | `src/api/endpoints/deposit/BasePp.cpp` |

There are **no unit or integration tests** for 4bill (`tests/src/tests` has none).

Structure: `FourBillPp : BasePp` (`FB.h:10`) owns the three HTTP calls and the auth block;
`FourBillPixPp` and `FourBillMercadoPagoPp` (both `final`) are near-copies (≈95% identical, see `diff`) that
differ in settings, required personal data, and what they extract from the find response. `FourBillFactory`
maps the stored `payment_provider_id` to the right subclass for webhooks (`Factory.cpp:8-21`).

---

## 1. Identity

| Item | Pix | MercadoPago |
| --- | --- | --- |
| Enum | `FourBillPix = 13` (`engine/include/engine/api/PaymentProvider.h:24`) | `FourBillMercadoPago = 17` (`:28`) |
| Enum string | `"FourBillPix"` | `"FourBillMercadoPago"` (`engine/src/PaymentProvider.cpp:37,42,67,72`) |
| DB `payment_provider.name` | `'FourBill'` | `'FourBillARS'` |
| Country / method | Brazil, Pix | Argentina, Mercado Pago (CBU/CVU) |
| `payment_provider.currency` | 8 (KZT!) at creation, **10 (BRL)** since `V1.304…:28-29` | 11 (ARS) |
| Deposit fee | ratio 0.03, no flat fee | ratio 0.07, flat 0 |
| Withdrawal fee | ratio 0.03, no flat fee | ratio 0.035, flat 0 (but see bug 1: the code uses the deposit fee) |
| Deposit / withdrawal | both | both |
| Created by | `migrations/V1.259__add_4bill_payment_provider.sql:1-2` | `migrations/V1.304__add_new_argentina_fourbill_pament_method.sql:2-3` |

Hints rows (`hints_per_currency_per_payment_provider`; UI hints and the provider's currency list):

- **13 / USD (3)**: created `V1.259…:4-6` (min 100, max 860000, default 100, withdrawal steps `[100]`, max 860000, default 2000); then `V1.260…:1-3` deposit hints `[100,500,1000,2000,2500,5000]`; `V1.261…:1-7` withdrawal steps `[500,1000,2000]`, default deposit 500; `V1.276…:9-12` min 200, deposit hints `[200,…,100000]`; `V1.278…:19-21` withdrawal hints `[500,1500,3000,5000,10000,20000]`, steps `[500]`, default withdrawal 1500.
- **13 / BRL (10)**: `V1.259…:6` min 1, max 500000, default 1, hints `[]`, steps `[1]`, max withdrawal 5000000, default 1.
- **17 / ARS (11)**: `V1.304…:20` min 1000, max 1500000, default 1000, steps `[10000]`, max withdrawal 1500000, default 10000.
- **17 / USD (3)**: `V1.304…:21` min 100, max 1000000, default 100, hints `[100,500,1000,2500,5000,10000]`, steps `[2000]`, max withdrawal 999999999, default 2000, withdrawal hints `[2000,…,20000]`.

Other rows touched: `player_source_type(12,'FourBillQA')` (`V1.259…:13`), renumbered to 11 by `V1.283…:22`. `V1.259…:8-10` also edits provider 12 (InternalCrypto), not ours.

Wiring: deposit dispatch `DepositAPI.cpp:193-194, 423-432`; withdrawal dispatch `WithdrawalAPI.cpp:1293-1378`; webhooks `AccountAPI.cpp:1148` (deposit), `:1173` (withdrawal); handlers `DepositAPI.cpp:1387-1480`, `WithdrawalAPI.cpp:1806-1905+`.

---

## 2. Outgoing calls

All three calls share: `POST`, `Content-Type: application/json`, body = `json_t::dump()` (compact; keys in
**alphabetical** order because `json_t` is `std::map`-backed), **TLS certificate validation disabled**
(`set_validate_certificates(false)`, `FB.cpp:86,193,237`), no timeout set (cpprest default 30 s), **no retries**,
no auth header — authentication is the `auth` object in the body.

Base URL: env `POKERCASTA_FOURBILL_BASE_URL` (default `https://api.betterbro.com`,
`scripts/set_default_env_variables.py:93`), expanded in the config template into three full URLs
(`config/config.local.template:377-380`).

### 2.1 Auth block (`prepareAuthData`, `FB.cpp:273-286`)

```json
"auth": { "key": <u64 unix seconds>, "point": <u64 point_id>, "hash": "<32 lowercase hex>" }
```

1. `key` = `getUnixTimestamp()` = seconds since epoch (`engine/src/engine/utils/Util.cpp:44-47`), a JSON **number**. 4bill calls it a session key chosen by the merchant.
2. `point` = the method's `point_id` setting (Pix or MercadoPago), JSON number.
3. `hash` = `lowercase(hex(MD5( decimal(point_id) + secret_key + decimal(key) )))` — plain concatenation, no separators, `boost::format("%1%%2%%3%")`. `md5hex` emits upper-case hex (`Util.cpp:88-97`), lower-cased by `to_lower_copy`.
4. `secret_key` is per method (Pix / MercadoPago).

### 2.2 Create deposit — `POST {base}/transaction/create`

Setting `payments.fourbill.deposit_api_address`. Built in `createDepositTransaction` (`FB.cpp:33-122`).

Pre-checks (`FB.cpp:43-48`): empty `customerIp` (from the player's `X-Real-Ip`) → `BadRequestException(SignUpErrorCode::EmptyXRealIp)` unless setting `ip_data.key` equals the magic `"INVALID_IP_DATA_API_KEY"` (dev); then the subclass's `validateClientDataBeforeRequest` (Pix: `tax_id` non-empty, `Pix.cpp:861-869`; MP: `tax_id`, `first_name`, `last_name` non-empty, `MP.cpp:932-947`).

Body:

| JSON path | Type | Value | Source |
| --- | --- | --- | --- |
| `auth` | object | 2.1 | `FB.cpp:50` |
| `fields.traffic_type` | string | `"ftd"` if the player has no approved deposit in the **payment currency** money config, else `"std"`; key present only when `isFtd` has a value (always, from both subclasses) | `FB.cpp:52-55`, `Pix.cpp:165`, `MP.cpp:176` |
| `fields.first_name` | string | only if given (MP always, Pix never) | `FB.cpp:57-60` |
| `fields.last_name` | string | only if given (MP always) | `FB.cpp:62-65` |
| `fields.email` | string | player's current email | `FB.cpp:67` |
| `fields.tax_id` | string | client's `document_id` (CPF for Pix, DNI/CUIT for MP) | `FB.cpp:68` |
| `account_id` | u64 | setting `account_id` (shared by both methods) | `FB.cpp:70` |
| `wallet_id` | u64 | method `wallet_id` | `FB.cpp:71` |
| `service_id` | u64 | method `payin_service_id` | `FB.cpp:72` |
| `amount` | i64 | total in **minor units (cents/centavos), integer** | `FB.cpp:74` |
| `amount_currency` | string | `"BRL"` / `"ARS"` (`payment_provider.currency`) | `FB.cpp:75` |
| `locale` | string | player's app language if in setting `available_languages` (`["en","pt"]`), else `"en"` | `FB.cpp:76`, `BasePp.cpp:107-111` |
| `external_customer_id` | u64 | our player id (number) | `FB.cpp:77` |
| `customer_ip_address` | string | `X-Real-Ip` of the player's request | `FB.cpp:78` |
| `external_transaction_id` | string | our transaction uuid | `FB.cpp:79` |
| `point.return_url` | string | setting `result_url` + uuid (`$WEBSITE_ADDRESS/depositresult?order_id=<uuid>`) | `FB.cpp:81` |
| `point.callback_url` | string | `format(setting deposit_webhook_url, uuid)` = `$API_PUBLIC_HOST/public/fourbill/deposit_webhook/<uuid>` | `FB.cpp:82-83` |

Note `point` is both a number inside `auth` and an object at top level.

Amount (`Pix.cpp:93-108`, `MP.cpp:101-116`):
1. `depositCurrency = payment_provider.currency` (`PaymentProviderMysqlImpl::getCurrency`); Invalid → 500.
2. `converted = fromBaseCurToPaymentCur(requestedUsd, depositCurrency)` (`lrint`, at the live rate).
3. `fee = calculateFee(converted, isDeposit=true)` = `ceil(x/(1-r) - x)` (r = 0.03 Pix / 0.07 MP; `BasePp.cpp:61-67`).
4. `total = converted + fee` → `amount`.

Response handling (`FB.cpp:94-121`):
- Body parsed as JSON (non-JSON → exception).
- Error if HTTP ≠ 200 **or** body has `error` and `error.code != 0` → `BadRequestException(DepositPreparationFailed, "response code…")`.
- Any exception in the block → `InternalErrorException(DepositPreparationFailed, "FourBill deposit preparation error", {"response": what(), "request": requestBody})` (`FB.cpp:110-115`).
- Fields read on success (in the subclass): `response.result.pay_url` (string, the redirect URL, `.at()` → missing throws) and `response.result.id` (**number**, `value<id_t>`; stored as decimal string `external_transaction_id`) (`Pix.cpp:187-191`, `MP.cpp:198-202`).

### 2.3 Create payout — `POST {base}/transaction/pay`

Setting `withdrawal_api_address`. Built in `createWithdrawalTransaction` (`FB.cpp:124-229`). Same `X-Real-Ip` check
(the IP is the one persisted with the player's withdrawal request, `WithdrawalAPI.cpp:727-730`, read back at
`:1313,1356`). No `validateClientDataBeforeRequest`.

| JSON path | Type | Value | Source |
| --- | --- | --- | --- |
| `auth` | object | 2.1 | `FB.cpp:134` |
| `fields.pix_key` | string | if `pix` non-empty | `FB.cpp:136-141` |
| `fields.tax_id` | string | = `pix` if `pix` non-empty, else `document_id` | `FB.cpp:139,144` |
| `fields.tax_id_country` | string | `"BRA"` if `pix` non-empty | `FB.cpp:140` |
| `fields.email` | string | player email, only if non-empty **and** `pix` empty (i.e. MercadoPago) | `FB.cpp:148-151` |
| `fields.phone` | string | if `phone_number` non-empty | `FB.cpp:153-156` |
| `fields.cbuCvu` | string | if `cbu_cvu` non-empty (camelCase key!) | `FB.cpp:158-161`, `Keys.cpp:686-690` |
| `fields.first_name`, `fields.last_name` | string | `card_holder_name` split at the **first** space (rest = last name); no space → `BadRequestException(DepositInsufficientData,"Invalid full name provided")` | `FB.cpp:163-176` |
| `account_id` | u64 | setting | `FB.cpp:178` |
| `wallet_id` | u64 | method `wallet_id` | `FB.cpp:179` |
| `service_id` | u64 | method `payout_service_id` | `FB.cpp:180` |
| `locale` | string | `"en"` constant | `FB.cpp:183` |
| `amount` | i64 | minor units | `FB.cpp:184` |
| `amount_currency` | string | `"BRL"` / `"ARS"` | `FB.cpp:185` |
| `point.callback_url` | string | `format(withdrawal_webhook_url, uuid)` = `$API_PUBLIC_HOST/public/fourbill/withdrawal_webhook/<uuid>` (no `return_url`) | `FB.cpp:186-187` |
| `external_customer_id` | u64 | player id | `FB.cpp:188` |
| `customer_ip_address` | string | persisted `X-Real-Ip` | `FB.cpp:189` |
| `external_transaction_id` | string | uuid | `FB.cpp:190` |

Where the inputs come from: `getWithdrawalParametersV2` re-reads the original withdrawal-request row's
`request_to_payment_provider` JSON (`pix`, `document_id`, `card_holder_name`, `phone_number`, `crypto_wallet`,
`cbu_cvu`, …) and the player's email (`WithdrawalAPI.cpp:2531-2564`). **For Pix the `pix` argument is filled
with `document_id`** (`WithdrawalAPI.cpp:1306`, "TODO: better handling"), so Pix payouts always send
`pix_key = tax_id = document_id` (the CPF used as the Pix key) and `tax_id_country = "BRA"`. MercadoPago passes
the real `pix` (normally empty) → `tax_id = document_id`, plus email, phone, cbuCvu, names.

Amount (`Pix.cpp:277-320`, `MP.cpp:288-333`): `funds` = amount of the original withdrawal-request row (base
currency) → `converted = fromBaseCurToPaymentCur(funds, payment_provider.currency)` →
`fee = calculateFee(converted, isDeposit=**true**)` → `total = converted - fee` → `amount`.

Response: same checks as 2.2 but code `WithdrawalPreparationFailed` (`FB.cpp:209-226`). Field read:
`response.id` (number) → `external_transaction_id` (`Pix.cpp:343`, `MP.cpp:355`). **Not** `response.result.id`.

### 2.4 Find transaction — `POST {base}/transaction/find`

Setting `find_transaction_api_address`. `findTransaction` (`FB.cpp:231-271`).

Body: `{"auth": {…}, "external_transaction_id": "<uuid>"}`.

Error checks as above (code `FourBillTransactionFindError`), but **every exception is caught and only logged**
(`FB.cpp:261-268`); the function returns whatever was parsed (possibly `null`, possibly an error body).

Fields read by callers (`Pix.cpp:428-502, 640-712`; `MP.cpp:440-526, 671-759`):

| Path | Type | Use |
| --- | --- | --- |
| `response` | object | required, else 400 (`DepositFailToParseStatusResponse` / `StatusExtractionFailed`) |
| `response.status` | integer | status code, table 3.3; default 0 (=NEW) if missing |
| `response.id` | integer | 4bill transaction id → `external_transaction_id` |
| `response.amount` | integer minor units | paid amount |
| `response.amount_currency` | string | currency code |
| `response.fields.tax_id` | string | deposit (both): required; Pix withdrawal: required if `fields` present; MP withdrawal: not read ("4bill not providing in find response for mercado cbucvu/phone/taxid", `MP.cpp:736`) |
| `response.fields.pix_key` | string | Pix withdrawal: required if `fields` present |
| `response.fields.first_name`, `last_name` | string | MP deposit and MP withdrawal: required |

Missing `response.fields` → deposit: 400 `DepositInsufficientData`; withdrawal: tolerated (no throw).

---

## 3. Incoming callbacks

### 3.1 Routes and routing

| Callback | Route | Handler |
| --- | --- | --- |
| Deposit | `GET /public/fourbill/deposit_webhook/:external_transaction_id` (`AccountAPI.cpp:1148`, `ZeroValidator`) | `DepositAPI.cpp:1387-1480` |
| Withdrawal | `GET /public/fourbill/withdrawal_webhook/:external_transaction_id` (`AccountAPI.cpp:1173`) | `WithdrawalAPI.cpp:1806-1905+` |

Only **GET** is registered. The path parameter is **our** uuid (we put it in `callback_url`). Query string and body
are ignored entirely.

Routing (both handlers): `SELECT payment_provider_id FROM transaction WHERE uuid = :uuid` (first row), unknown
uuid → 400; `FourBillFactory::makePaymentProvider(ppType)` → Pix or MercadoPago, anything else → 400
"can't handle payment provider".

### 3.2 Authentication

**None.** The callback is a notify-only trigger: "4bill notifies us that transaction changed its status to the
final one. In this case we should ask directly the status via API" (`Pix.cpp:377`). The truth comes from the
signed-by-auth `find` call (2.4). Anyone who knows a uuid can trigger a re-check (harmless apart from load).

### 3.3 Status codes (`Status.h:8-21`, `Status.cpp:35-57`)

`response.status` integer → our enum: `-1 Invalid, 0 NEW, 1 SUCCESS, 2 FAILED, 3 CANCELLED, 4 REVERSED, 5 EXPIRED,
6 AUTHORIZED, 10 PENDING`; any other integer → Invalid. String names (unused on the wire) `NEW, SUCCESS, …`.
`isFinal`: SUCCESS, FAILED, CANCELLED, REVERSED, EXPIRED.

### 3.4 Deposit callback processing (`Pix.cpp:375-603`, `MP.cpp:387-634`)

1. Query `transaction` by uuid, latest row (`ORDER BY id DESC LIMIT 1`), with sub-selects `a` = amount and `b` = fee of the `DepositLinkGeneratedByPaymentProvider` row (`Pix.cpp:380-405`).
2. No row → 400 `DepositNoTransactionUuid`; latest is `DepositWebhookApprovedByPaymentProvider` → 400 `DepositAlreadyFinished`; latest is the link row and `a`/`b` NULL → 500.
3. `find` (2.4); no `response` → 400.
4. Status mapping:

| 4bill status | Our `TransactionType` | `UpdateBalanceReason` | Effect | Handler action (`DepositAPI.cpp:1431-1466`) |
| --- | --- | --- | --- | --- |
| 1 SUCCESS | `DepositWebhookApprovedByPaymentProvider` | `DepositApproveByPp` | **credit** | notify `DepositApproveByPp` (with delta, documentId) + bonuses; 200 |
| 2 FAILED | `DepositRequestedByPlayerFailed` | `DepositRequestByPlayerFail` | row | notify `DepositDeclineByPp`; 200 |
| 3 CANCELLED | `DepositWebhookDeclinedByPaymentProvider` | `DepositDeclineByPp` | row | notify `DepositDeclineByPp`; 200 |
| 10 PENDING | `DepositWebhookAwaitFiatReceived` | `DepositQueueByPp` | row | 200 |
| 5 EXPIRED | `DepositLinkExpired` | `ExpireDepositLink` | row | 200 |
| 0 NEW, 4 REVERSED, 6 AUTHORIZED | — | — | none | 400 `IncorrectDepositWebhookStatus` |
| other | — | — | none | 400 |

5. Extract `response.id`; `response.fields.tax_id` (both) and, MP only, `first_name`, `last_name` (missing → 400; MP uses error code `WithdrawalDataExtractionFailed` even for deposits, `MP.cpp:514-526`).
6. Amounts (`Pix.cpp:545-572`):
   - `paid = {RealMoney, CurrencyTools::fromString(response.amount_currency)}, response.amount` (integer minor units; no float parsing).
   - `paidUsd = fromPaymentCurToBaseCur(paid)` at the **current** rate.
   - `feeLocal = {latestRow.money_type, latestRow.currency}, b`; `feeUsd = fromPaymentCurToBaseCur(feeLocal)`.
   - `delta = paidUsd - feeUsd`.
7. One `updateBalance` row (`Pix.cpp:574-596`): type/reason from the table, fee = `feeUsd`, external id = `response.id`, request = `{"transaction_uuid": uuid}` (the synthetic callback body), response = the full find response, documentId = `tax_id`, MP also cardHolderName = `"first last"`.
8. Returns `{transaction_type, player_id, transaction_uuid, delta, document_id}`.

Response to 4bill: 200 empty body; 400 with the message as a JSON string; 500 generic. A duplicate callback after
success answers **400**.

### 3.5 Withdrawal callback processing (`Pix.cpp:605-834`, `MP.cpp:636-900`)

1. Latest row by uuid; none → 400 `WithdrawalNoTransactionUuid`; latest is `WithdrawalWebhookApprovedByPaymentProvider` → 400 `WithdrawalAlreadyFinished`.
2. `getLatestWithdrawalApprovalAmounts(uuid)`: the latest row of type `WithdrawalApprovedByPrm` or `WithdrawalApprovedByRiskManager` → its `amount`, `fee` (base currency) (`WithdrawalApprovalLookup.cpp:11-31`). None → 500 `WithdrawalInsufficientData`.
3. `find`; no `response` → 400 `StatusExtractionFailed`.
4. Status mapping:

| 4bill status | Our `TransactionType` | `UpdateBalanceReason` | Balance effect (`BalanceController.cpp:258-361`) | Handler (`WithdrawalAPI.cpp:1849-1902`) |
| --- | --- | --- | --- | --- |
| 1 SUCCESS | `WithdrawalWebhookApprovedByPaymentProvider` | `WithdrawalApproveByPp` | pending −(amount+fee) | notify `WithdrawalApproveByPp`; 200 `null` |
| 2 FAILED, 3 CANCELLED | `WithdrawalWebhookDeclinedByPaymentProvider` | `WithdrawalWebhookDeclineByPp` | `withdrawalCancel`: balance +amount, pending −amount | notify `WithdrawalWebhookDeclineByPp`; 200 |
| 10 PENDING | `WithdrawalWebhookQueuedByPaymentProvider` | `WithdrawalWebhookQueueByPp` | row only | notify; 200 |
| 5 EXPIRED | `DepositLinkExpired` (sic) | `ExpireDepositLink` | row only — money stays pending | 200 |
| 0, 4, 6, other | — | — | none | 400 `IncorrectWithdrawalWebhookStatus` |

5. Fields: `response.id`, `amount`, `amount_currency`; Pix: `fields.pix_key`, `fields.tax_id` (if `fields`); MP: `fields.first_name`, `fields.last_name` (if `fields`).
6. `funds = {currency from find}, amount` → `fromPaymentCurToBaseCur` — used **only** to detect conversion failure and to take the money config; the recorded delta is `withdrawalApproval.amount` (base currency), fee `withdrawalApproval.fee` (`Pix.cpp:756-829`).
7. Row: request = `{"transaction_uuid": uuid}`, response = find response, external id = `response.id`; Pix: pix + documentId; MP: cardHolderName `"first last"`, phone (never set), cbuCvu (never set) in the `pix` column.
8. Returns (non-approved) `{transaction_type, player_id, transaction_uuid, pix?}` (Pix) or `{…, cbuCvu?, email?, phone?, first_name?, last_name?}` (MP); approved: `{transaction_type, player_id}`. Empty result → handler 500 "transaction is empty".

Handler responses: success → `fireOkResponse(json_t{})` → 200 body `null`; 400/500 as for deposits.

---

## 4. Polling / status checks

No scheduled polling. The `find` call (2.4) is made only when a callback arrives. If 4bill never calls back, the
deposit/withdrawal stays in its last state.

---

## 5. Balance / DB effects

`transaction` rows through `BalanceController::updateBalance` (credits also `balance` + `balance_audit`).
Positional `TransactionParams`: type, fee, countryTax, pp, playerPaymentMethodId, uuid, externalId, request,
response, transactionId, cardHolderName, phoneNumber, cryptoWallet, pix, documentId (`TransactionParams.h:15-31`).

### Deposit

| Step | Row type / reason | Delta (currency!) | fee | Other columns | Source |
| --- | --- | --- | --- | --- | --- |
| Client request | `DepositRequestedByPlayer` / `DepositLinkGenerationByPp` | requested USD | — | request = client body | `DepositAPI.cpp:383-391` |
| FX to BRL/ARS fails | `DepositCurrencyConversionFailed` / `DepositCurrencyConversionFail` | requested USD | — | response = error | `Pix.cpp:58-104` |
| FX back fails | same | — | | | `Pix.cpp:110-124` |
| 4bill rejects / transport error | `DepositLinkGenerationByPaymentProviderFailed` / `DepositRequestByPlayerFail` | requested USD | fee in USD | request/response bodies, documentId, MP cardHolderName | `Pix.cpp:126-160,173-179` |
| Validation `BadRequestException` (no document id, no names, empty IP) | thrown up; `DepositAPI` writes `DepositLinkGenerationByPaymentProviderFailed` and answers 500 `DepositPreparationFailed` | | | | `DepositAPI.cpp:512-537` |
| Link created | `DepositLinkGeneratedByPaymentProvider` / `DepositLinkGenerationByPp` | **converted amount in BRL/ARS** (not USD) | fee in **BRL/ARS** | external id = `response.result.id`, request/response, documentId, MP cardHolderName | `Pix.cpp:193-215`, `MP.cpp:205-226` |
| Callback | table 3.4 | `paidUsd - feeUsd` (USD) | `feeUsd` | external id, find response, documentId | `Pix.cpp:574-596` |

`DepositLinkGenerationByPp` is one of the reasons allowed with a delta whose money config differs from the
player's balance (`BalanceController.cpp:205-210`); that is why the link row can be in BRL/ARS.

### Withdrawal (called from `finalizeWithdrawalApproval`, after PRM / risk-manager approval)

| Step | Row type / reason | Delta | fee | Effect | Source |
| --- | --- | --- | --- | --- | --- |
| FX fails | `WithdrawalConversionToPaymentProviderCurrencyFailed` / `WithdrawalCurrencyToPpCurrencyConversionFail` | base funds | — | `withdrawalCancel` (refund) | `Pix.cpp:238-283` |
| 4bill rejects | `WithdrawalRequestDeclinedByPaymentProvider` / `WithdrawalRequestDeclineByPp` | base funds | — | `withdrawalCancel` (refund) | `Pix.cpp:285-337` |
| Accepted | `WithdrawalRequestApprovedByPaymentProvider` / `WithdrawalRequestApproveByPp` | **converted BRL/ARS** | fee BRL/ARS | row only; caller commits and notifies `WithdrawalRequestApproveByPp` with pix/documentId | `Pix.cpp:345-372`, `WithdrawalAPI.cpp:1312-1334` |
| Callback | table 3.5 | `withdrawalApproval.amount` (USD) | `withdrawalApproval.fee` | per table | `Pix.cpp:766-829` |

Successful request answers `{"withdrawal_info": "withdrawal requested succesfully"}` (sic).

---

## 6. Settings (`payments.fourbill.*`, `Settings.cpp:527-549`, template `config.local.template:374-397`)

| Key | Type | Meaning |
| --- | --- | --- |
| `deposit_api_address` | string | `{base}/transaction/create` |
| `withdrawal_api_address` | string | `{base}/transaction/pay` |
| `find_transaction_api_address` | string | `{base}/transaction/find` |
| `deposit_webhook_url` | string, boost format with `%1%` = uuid | our callback URL |
| `withdrawal_webhook_url` | string, `%1%` = uuid | our callback URL |
| `result_url` | string, uuid appended | player return URL |
| `account_id` | u64 | merchant account (shared) |
| `available_languages` | set<string> | allowed `locale` values (`["en","pt"]`) |
| `pix.secret_key` / `mercado_pago.secret_key` | string, **secret** | auth hash key |
| `pix.payin_service_id` / `mercado_pago.payin_service_id` | u64 | deposit `service_id` |
| `pix.payout_service_id` / `mercado_pago.payout_service_id` | u64 | payout `service_id` |
| `pix.point_id` / `mercado_pago.point_id` | u64 | `auth.point` |
| `pix.wallet_id` / `mercado_pago.wallet_id` | u64 | `wallet_id` |

Global: `ip_data.key` (only compared with `"INVALID_IP_DATA_API_KEY"` to skip the IP check),
`base_real_money_currency`.

---

## 7. Nuances

1. 4bill amounts are **integer minor units** in both directions (unlike UnityFinance/Payplay decimal strings).
2. Currency is `payment_provider.currency`, not hard-coded. Before `V1.304` the Pix row said KZT (8): historical link rows may be in KZT.
3. `auth.key` is the Unix time in **seconds**; two requests in the same second reuse the key (4bill accepted it).
4. MD5 input order: point id, secret, key; decimal integers, no separators; lowercase hex output.
5. JSON key order is alphabetical (std::map); 4bill doesn't seem to care (no body signature).
6. The deposit response nests under `response.result`; the payout response under `response` directly.
7. `id`s are JSON numbers; stored as decimal strings.
8. Callbacks are GET with our uuid in the path; the body is never read; status comes from `find`.
9. Pix payout sends the CPF (`document_id`) as `pix_key` and `tax_id`, with `tax_id_country = "BRA"`; email only for non-Pix.
10. `cbuCvu` is camelCase in the request, unlike every other key.
11. Name split for payouts: first space; "Maria de la Cruz" → `Maria` / `de la Cruz`.
12. `traffic_type` (`ftd`/`std`) is sent on deposits; payouts send `locale: "en"` always.
13. Deposit credit = 4bill's reported amount converted at callback time minus the link fee converted at callback time — FX moves between request and callback change the credit.
14. Fee for payouts uses the **deposit** fee ratio and the deposit gross-up formula, then is subtracted (bug 1, but it is today's behaviour).
15. The X-Real-Ip check is skipped when `ip_data.key == "INVALID_IP_DATA_API_KEY"` (dev/test).
16. `locale` falls back to `en` (MP players in Spanish get English).
17. MP deposit requires `first_name` and `last_name` in the client's deposit body (`MP.cpp:44-54`); Pix requires only `document_id`.
18. A duplicate callback after success answers 400.

---

## 8. Bugs and smells

| # | Where | What | Impact |
| --- | --- | --- | --- |
| 1 | `Pix.cpp:318`, `MP.cpp:329` | Payout fee computed with `calculateFee(…, isDeposit=true)`: deposit ratio and deposit formula `ceil(x/(1-r)-x)`. | MP charges 7% gross-up instead of 3.5%; Pix uses the right ratio by coincidence (0.03 both) but the wrong formula. |
| 2 | `MP.cpp:346-348` | Error return `json_t{ "error", { "…" } }` builds a JSON **array** `["error",["…"]]`, not an object. | `WithdrawalAPI.cpp:1357` checks `.contains("error")` (false on an array) → the failed payout is committed and notified as `WithdrawalRequestApproveByPp` and answered 200, while `withdrawalCreationFail` already refunded the player. |
| 3 | `WithdrawalAPI.cpp:1847` | `documentId` read from key `"transaction_type"`. | Notification carries the transaction type as document id. |
| 4 | `Pix.cpp:672-676`, `MP.cpp:703-707` | Payout EXPIRED mapped to `DepositLinkExpired`/`ExpireDepositLink`. | Funds stay in pending withdrawal forever; no refund. |
| 5 | `Pix.cpp:629-632`, `MP.cpp:660-663` | Only "latest is Approved" is guarded. A second FAILED/CANCELLED callback (or one after another row) runs `withdrawalCancel` again. | **Double refund**; `withdrawalCancel` doesn't check pending (`BalanceController.cpp:1258-1313`). A SUCCESS after a decline also subtracts pending. |
| 6 | `Pix.cpp:413`, `MP.cpp:425` | Same for deposits, plus no row lock around read-check-write. | Concurrent SUCCESS callbacks can double-credit. |
| 7 | `Pix.cpp:560-562`, `MP.cpp:591-593` | Link fee `b` (stored in BRL/ARS) is labelled with the **latest** row's currency. After a PENDING callback the latest row is USD, so `b` (BRL) is treated as USD. | Wrong fee deducted on the final callback (BRL amount taken as USD ≈ ×5 too much). |
| 8 | `Pix.cpp:165`, `MP.cpp:176` | `hasSuccessfulDeposits` is asked for the BRL/ARS money config, but approvals are stored in USD. | `traffic_type` is always `"ftd"`. |
| 9 | `FB.cpp:261-268` | `findTransaction` swallows errors and returns the partial body; an HTTP-200 error body with a `response` key is processed as valid. | Wrong status decisions on 4bill errors; otherwise a confusing 400 "No 'response'". |
| 10 | `FB.cpp:86,193,237` | TLS validation disabled. | MITM on payouts/status. |
| 11 | `FB.cpp:45,131` vs `Pix.cpp:37` | Empty-IP error uses `SignUpErrorCode::EmptyXRealIp` in the base, `DepositEmptyXRealIp` in the subclass; payouts use a deposit code too. | Wrong error domains. |
| 12 | `FB.cpp:129-176` | `BadRequestException`s thrown outside the `try` (empty IP, bad full name) escape `createWithdrawalTransaction`; `Pix.cpp:338-341` `catch (...)` returns `{"error": "unknown error…"}` **without** writing a decline row. MP's `catch (...)` (`MP.cpp:350-353`) likewise. | Payout neither sent nor refunded; caller returns 500 (`contains("error")` true for Pix) and the transaction guard is not committed — state depends on the outer guard. |
| 13 | `Pix.cpp:169-172`, `MP.cpp:180-183` | `catch (BadRequestException) { throw error; }` slices nothing but rethrows a copy; `DepositAPI` turns it into 500 `DepositPreparationFailed`. | Client validation errors (missing document id) become 500. |
| 14 | `Pix.cpp:187-191` | `.at("response").at("result").at("pay_url")` after the success row path is outside any try; a 200 without `pay_url` throws to `DepositAPI`. | Handled (failed row), but the 4bill transaction exists without our link row. |
| 15 | `MP.cpp:514-526` | Deposit extraction errors use `WithdrawalErrorCode::WithdrawalDataExtractionFailed`. | Wrong code. |
| 16 | `MP.cpp:727-760, 848-867` | `email`, `cbuCvu`, `phone` declared, never extracted (commented out), yet copied into rows/results. | Dead fields; MP payout rows have no tax id/phone/cbu. |
| 17 | `MP.cpp:134, 537, 767` | `fullName = "%1% %2%"` of optionals: never empty (at least `" "`). | `cardHolderName = " "` stored when names are absent. |
| 18 | `Pix.cpp`/`MP.cpp` (whole files) | ~870 lines duplicated per method; withdrawal-webhook approved and non-approved branches identical except the return. | Port as one parametrised provider. |
| 19 | `DepositAPI.cpp:1470`, `WithdrawalAPI.cpp:1806+` | `fireBadRequest(exception.what())` drops exception `data` (the find response, the status code). | Poor diagnostics. |
| 20 | `AccountAPI.cpp:1148,1173` | Only GET is routed for callbacks. | If 4bill switches to POST, callbacks 404/405 silently. |
| 21 | `FB.cpp:276` | Session key = seconds; no nonce. | Possible "duplicate key" rejections at >1 req/s if 4bill enforces uniqueness. |
| 22 | `V1.259…:2` | Provider created with currency 8 (KZT) for a BRL method, fixed only in `V1.304…:28`. | Historic Pix rows may be in KZT. |
| 23 | `Pix.cpp:476-482` | Status passed as exception `data`, message has no status. | Logs miss the status. |

---

## 9. Draft typed contract (for YAML specs)

### Enums

```yaml
FourBillStatus: integer_enum      # response.status
  NEW: 0, SUCCESS: 1, FAILED: 2, CANCELLED: 3, REVERSED: 4, EXPIRED: 5, AUTHORIZED: 6, PENDING: 10
FourBillTrafficType: string_enum  # fields.traffic_type
  [ftd, std]
```

### Shared models

`FourBillAuth`: `key: u64` (unix seconds), `point: u64`, `hash: string` (pattern `^[0-9a-f]{32}$`).

`FourBillError` (optional in every response): `code: i64` (0 = no error), other fields unknown (`json`).

### Operation `createDeposit` — `POST /transaction/create`, `body: json::FourBillCreateDepositRequest`

| Field | Type |
| --- | --- |
| `auth` | `FourBillAuth` |
| `fields` | `FourBillDepositFields` |
| `account_id` | u64 |
| `wallet_id` | u64 |
| `service_id` | u64 |
| `amount` | i64 (minor units, > 0) |
| `amount_currency` | string (ISO 4217: BRL, ARS) |
| `locale` | string (`en`, `pt`) |
| `external_customer_id` | u64 |
| `customer_ip_address` | string |
| `external_transaction_id` | uuid |
| `point` | `FourBillPointUrls` (`return_url: string`, `callback_url: string`) |

`FourBillDepositFields`: `traffic_type: FourBillTrafficType`, `email: string`, `tax_id: string`,
`first_name: optional<string>`, `last_name: optional<string>`.

Response `200: json::FourBillCreateDepositResponse`: `response: optional<{ result: { id: u64, pay_url: string } }>`,
`error: optional<FourBillError>`. Success = HTTP 200 and (`error` absent or `error.code == 0`).

### Operation `createPayout` — `POST /transaction/pay`, `body: json::FourBillCreatePayoutRequest`

Same as deposit minus `fields.traffic_type`/`point.return_url`, with:

`FourBillPayoutFields`: `tax_id: string`, `pix_key: optional<string>`, `tax_id_country: optional<string>` (`BRA`),
`email: optional<string>`, `phone: optional<string>`, `cbuCvu: optional<string>`, `first_name: optional<string>`,
`last_name: optional<string>`; `point: { callback_url: string }`; `locale` const `en`.

Response `200`: `response: optional<{ id: u64 }>`, `error: optional<FourBillError>`.

### Operation `findTransaction` — `POST /transaction/find`, `body: json::FourBillFindRequest`

Request: `auth: FourBillAuth`, `external_transaction_id: uuid`.

Response `200: json::FourBillFindResponse`:

| Field | Type |
| --- | --- |
| `response.id` | u64 |
| `response.status` | `FourBillStatus` |
| `response.amount` | i64 (minor units) |
| `response.amount_currency` | string |
| `response.fields` | optional object: `tax_id: optional<string>`, `pix_key: optional<string>`, `first_name: optional<string>`, `last_name: optional<string>` (others may exist) |
| `error` | `optional<FourBillError>` |

### Callbacks (incoming)

- `GET /fourbill/deposit_webhook/{transaction_uuid}` — `query: {transaction_uuid: uuid}`; responses `200: none`, `400: json::Error`.
- `GET /fourbill/withdrawal_webhook/{transaction_uuid}` — same.

No body, no signature: the handler must call `findTransaction` with the method's credentials (picked by the
stored transaction's provider id) before changing anything.
