# UnityFinance — source notes

Read from `services/account_service` (old code) on 2026-12-14. These notes replace reading the code.

Paths below are relative to `services/account_service/api/`. Short names:

| Short | Path |
| --- | --- |
| `UF.cpp` | `src/api/endpoints/deposit/unityfinance/UnityFinancePp.cpp` |
| `UF.h` | `include/api/endpoints/deposit/unityfinance/UnityFinancePp.h` |
| `UFStatus.cpp` / `.h` | `src/…/unityfinance/UnityFinancePpDepositStatus.cpp`, `include/…/UnityFinancePpDepositStatus.h` |
| `UFMethod.cpp` / `.h` | `src/…/unityfinance/UnityFinancePaymentMethod.cpp`, `include/…/UnityFinancePaymentMethod.h` |
| `DepositAPI.cpp` | `src/api/endpoints/deposit/DepositAPI.cpp` |
| `BasePp.cpp` | `src/api/endpoints/deposit/BasePp.cpp` |
| `Tests` | `tests/src/tests/UnityFinancePpTests.cpp` |

UnityFinance speaks an Interkassa-style protocol (every field `ik_*`, SHA-256/base64 signature over sorted
`ik_` values). The class implements `IPaymentProvider` directly, **not** `BasePp` (`UF.h:10`); it only calls the
static `BasePp::calculateFee`.

---

## 1. Identity

| Item | Value | Source |
| --- | --- | --- |
| Enum | `engine::api::PaymentProvider::UnityFinance = 14`, string `"UnityFinance"` | `engine/include/engine/api/PaymentProvider.h:25`, `engine/src/PaymentProvider.cpp:38,68` |
| DB row | `payment_provider(id=14, name='UnityFinance', currency=2 (EUR), deposit_fee_ratio=0.08, deposit_fee_funds=35, logo='')` | `migrations/V1.283__add_unityfinance_payment_provider.sql:1-2` |
| Withdrawal fee columns | not set (NULL / default) | same |
| Hints rows | `(14, EUR=2)`: min 100, max 100000, default 100, deposit hints `[100,200,500,1000,2000,5000]`, withdrawal steps `[0]`, max/default withdrawal 0; `(14, USD=3)`: min 200, max 110000, default 200, 16 deposit hints, withdrawals 0 | `V1.283…:4-20` |
| QA source | `player_source_type(12,'UnityFinanceQA')` (and FourBillQA renumbered to 11) | `V1.283…:22-23` |
| **Archived** | `update payment_provider set active=false, archived_at=now() where id=14` | `migrations/V1.287__add_insideex_payment_provider_and_argentian_peso_currency.sql:25` |
| Payment methods (UF side) | `apay` (Apple Pay), `gpay` (Google Pay); our enum `UfPaymentMethod {Invalid=0, ApplePay=1, GooglePay=2}` | `UFMethod.h:8-14`, `UFMethod.cpp:24-28` |
| Currencies | Deposit is **always EUR** (hard-coded, `UF.cpp:102`); EUR must be among the provider's hint currencies (`hints_per_currency_per_payment_provider`) or the deposit fails (`UF.cpp:95-106`). Player's balance currency is the base real-money currency (USD). |
| Deposit | yes (hosted page, redirect URL obtained server-side) |
| Withdrawal | **no**: `requestWithdrawal`, `processWithdrawalWebhook`, `approveWithdrawalByPrm`, `approveDepositByPrm` return `{}` (`UF.cpp:39-47, 446-456`); UF is not wired into `WithdrawalAPI.cpp` |
| Wiring | `DepositAPI.cpp:195` (response shaping), `:433-436` (dispatch), webhook route `AccountAPI.cpp:1149` |

The provider is archived in production data, so a port is only needed for history/reactivation.

---

## 2. Outgoing calls

### 2.1 Create invoice and obtain redirect URL ("process" action)

Called from `UnityFinancePp::requestDeposit` (`UF.cpp:49-207`) through `requestRedirectUrl` (`UF.cpp:458-525`).

**Transport**

| Item | Value |
| --- | --- |
| Method | `POST` |
| URL | the full value of setting `payments.unityfinance.base_url` (no path appended) (`UF.cpp:467`). Default env `https://old-pay.unityfinance.com` (`scripts/set_default_env_variables.py:155`) |
| Content-Type | `multipart/form-data; boundary=<payments.unityfinance.request_boundary>` (`UF.cpp:470,480`) |
| Auth headers | none; authentication is the `ik_sign` form field |
| TLS | certificate validation **disabled** (`set_validate_certificates(false)`, `UF.cpp:463`) |
| Redirects | not followed: `set_https_to_http_redirects(false)`, `set_max_redirects(0)` (`UF.cpp:464-465`) |
| Timeout | none set → cpprest default (30 s) |
| Retries | none |

**Body encoding (hand-built multipart)** (`UF.cpp:472-478`): for each field, in `std::map` (byte-wise key) order:

```
--<boundary>\r\n
Content-Disposition: form-data; name="<key>"\r\n
\r\n
<value>\r\n
```

There is **no closing `--<boundary>--` line**. The boundary is a static read once per process (`static const auto boundary`, `UF.cpp:470`).

**Fields** (`UF.cpp:138-150`; all strings):

| Field | Value | Notes |
| --- | --- | --- |
| `ik_act` | `"process"` | literal |
| `ik_am` | total amount in EUR as decimal string, `printf("%.2f", totalCents / 100.0)` | `totalCents = convertedEurCents + getFeeCents` (see 2.1.1) |
| `ik_co_id` | setting `checkout_id` | merchant checkout id |
| `ik_cur` | `"EUR"` | `CurrencyTools::toString(EUR)` |
| `ik_customer_email` | player's current email (`PlayerData::getEmail`) | missing email → `InternalErrorException(DepositInsufficientData)` (`UF.cpp:108-113`) |
| `ik_desc` | setting `deposit_description` (template: `"Deposit to PokerCasta"`) | |
| `ik_ia_u` | setting `deposit_webhook_url` (template: `$API_PUBLIC_HOST/public/unityfinance/deposit_webhook`) | interaction (webhook) URL, sent per request |
| `ik_payment_currency` | `"EUR"` | same as `ik_cur` |
| `ik_payment_method` | `"apay"` if request `platform` parses to `ios` or `macos`, otherwise `"gpay"` | `UF.cpp:124-134`; `platform` is case-sensitive, accepted spellings `ios`, `macos`, `osx`, `apple computer, inc.` (`engine/src/OsType.cpp:36-39`); anything else, including missing, → `gpay` |
| `ik_pm_no` | our transaction UUID (`transactionInfo.second`) | the merchant order number, echoed back in the webhook |
| `ik_result_url` | setting `result_url` + UUID (template: `$WEBSITE_ADDRESS/depositresult?order_id=` + uuid) | |
| `ik_sign` | signature, section 2.3 | computed over all the above |

#### 2.1.1 Amount computation (`UF.cpp:115-136`)

1. `parameters.first` = requested funds in base currency (USD cents, from the client's `amount`/`currency`/`money_type`).
2. `convertedFunds = ExchangeCalculator::fromBaseCurToPaymentCur(parameters.first, EUR)` → EUR cents, `std::lrint(usd/100 * rate * 100)` (`ExchangeCalculator.cpp:177-180`). ServiceError → section 5 "conversion failed".
3. `feeFunds = BasePp::calculateFee(db, convertedFunds, isDeposit=true, UnityFinance)`:
   `fee = ceil(x/(1-0.08) - x) + 35` cents (ratio from `deposit_fee_ratio`, plus the flat `deposit_fee_funds` added raw in cents, `BasePp.cpp:61-78`).
4. `totalDepositAmount = converted + fee` (`UF.cpp:136`), sent as `"%.2f"` of `total/100.0`.

#### 2.1.2 Response handling (`UF.cpp:483-524`)

- Expected status **302 Found** only. Any other status → `BadRequestException(DepositPreparationFailed, "response code…, reason…, response body…")`.
- Response headers are copied into a JSON object keyed by the header name **as received**; the code requires the exact key `"location"` (lower case, `UF.cpp:502`), else `BadRequestException(DepositPreparationFailed, "missing or invalid 'location' header…")`.
- Result: `(location, {"body": <raw body string>, "headers": {…}})`. The location is the URL the player is redirected to.
- Every exception inside (including the two `BadRequestException`s above, which are `std::exception`) is re-thrown as `InternalErrorException(DepositPreparationFailed, "UnityFinance deposit preparation error", {"response": what(), "request": request.to_string()})` (`UF.cpp:513-522`). `requestDeposit` does not catch it; `DepositAPI.cpp:512-538` records a `DepositLinkGenerationByPaymentProviderFailed` row and answers 500.

#### 2.1.3 Test mode

`is_test` in the client body is honoured only in builds with `__ALLOW_BOTS__` (`UF.cpp:152-157`); then no HTTP call is made and the URL is `"DummyRedirectUrl"` (`UF.cpp:160`). In production builds `isTest` is constant `false`.

### 2.2 No other outgoing calls

No status query, no refund, no withdrawal. Settings `api_key` and `user_id` are loaded but **never used** (`Settings.cpp:552,560`; zero callers).

### 2.3 Signature algorithm (`createUnityFinanceSignature`, `UF.cpp:527-553`)

Used both to sign outgoing requests and to verify webhooks.

1. Take the fields as a `std::map<string,string>` — keys sorted byte-wise ascending (`_` 0x5F sorts before lower-case letters).
2. Keep only keys whose first 3 characters are `ik_`, excluding `ik_sign` (and `is_test`, which is excluded explicitly although it does not start with `ik_`).
3. Concatenate each kept **value** followed by `:` (so the string is `v1:v2:…:vn:`).
4. Append the secret (`payments.unityfinance.signature_key`) → `v1:v2:…:vn:SECRET`.
5. SHA-256 of the bytes → 32 raw bytes (`OpenSSLTools::encodeSha256Raw`, `OpenSSLTools.cpp:175-185`).
6. Standard base64 (alphabet `A-Z a-z 0-9 + /`) **with `=` padding** (`engine/game/utils/Util.h:400-406`) → 44 characters.

The doc comment (`UF.cpp:529-538`) mentions sorting array values; arrays are **not** supported (fields are plain strings).

A unit test pins one vector (`Tests:10-40`): eleven fields `ik_act, ik_ia_u, ik_am, ik_co_id, ik_cur, ik_pm_no, ik_desc, ik_result_url, ik_payment_method, ik_payment_currency, ik_customer_email` with a test secret produce a fixed base64 string. Reuse that test vector in the port (the secret in the test is a test value; take it from the test file, do not copy it into docs).

---

## 3. Incoming webhook (deposit status)

### 3.1 Route

| Item | Value |
| --- | --- |
| Path | `POST /public/unityfinance/deposit_webhook` (`AccountAPI.cpp:1149`) |
| Validator | `ZeroValidator` (no auth, no body parsing by the framework) |
| Body | `application/x-www-form-urlencoded` in practice; swagger claims `multipart/form-data` (`swagger.yaml:6259-6339`), but the handler parses it as a query string |
| Handler | `AccountAPI::processUnityFinanceDepositWebhook` (`DepositAPI.cpp:1482-1553`) → `UnityFinancePp::processDepositWebhook` (`UF.cpp:209-444`) |

### 3.2 Parsing (`DepositAPI.cpp:1490`)

`json_t body = uri::split_query(uri::decode(request.body()))` — the **whole raw body is percent-decoded first**, then
split on `&` and `=`. Consequences: a value containing `%26`/`%3D` breaks the split; `+` is **not** turned into a
space by `uri::decode`. The resulting map (keys → string values) is converted to JSON and copied into a
`std::map<string,string>` (`UF.cpp:211-215`).

### 3.3 Payload fields used (all strings)

| Field | Use |
| --- | --- |
| `ik_sign` | signature to verify (3.4) |
| `ik_pm_no` | our transaction UUID (`UF.cpp:229`) |
| `ik_co_id` | must equal setting `checkout_id` (`UF.cpp:279-283`), else 400 `DepositDataMismatch` |
| `ik_trn_id` | provider transaction id → stored as `external_transaction_id` (`UF.cpp:286`) |
| `ik_inv_st` | invoice status (3.6) |
| `ik_am` | paid amount, decimal string (`UF.cpp:391`) |
| `ik_cur` | paid currency code (`UF.cpp:390`) |
| `is_test` | `"true"` → test mode, only in `__ALLOW_BOTS__` builds (`UF.cpp:217-222`); test mode uses secret `"DummySecretKey"` and checkout id `"DummyCheckoutId"` |

Fields documented in swagger but not read: `ik_act, ik_co_prs_id, ik_desc, ik_inv_id, ik_inv_crt, ik_inv_prc, ik_co_rfn, ik_customer_email, ik_payment_currency, ik_payment_method` — they still take part in the signature.

### 3.4 Signature verification (`checkUnityFinanceSignature`, `UF.cpp:555-587`)

1. Missing `ik_sign` → fail.
2. For these keys only, replace every `+` with a space (UF sends spaces as `+` and the whole-body decode does not convert them): `ik_desc, ik_error_desc, ik_inv_crt, ik_inv_prc, ik_customer_address, ik_customer_city, ik_customer_country, ik_customer_first_name, ik_customer_last_name, ik_customer_email` (`UF.cpp:564-581`).
3. Compute the signature over the whole map with the algorithm of 2.3 (all `ik_*` except `ik_sign`; every received `ik_` field counts, known or not).
4. The received `ik_sign` is percent-decoded **a second time** (`UF.cpp:584`) and compared with `==` (not constant-time).
5. Mismatch → `BadRequestException{0, "failed signature check"}` → HTTP 400.

The signature is checked **before** the DB lookup; the checkout id is checked **after** it.

### 3.5 Mapping to our transaction (`UF.cpp:231-283`)

One query on `transaction` where `uuid = ik_pm_no`, ordered by `id DESC LIMIT 1` (the latest row of the
lifecycle), selecting `id, player_id, type_id, money_type_id, currency_id, amount, fee, player_payment_method_id,
payment_provider_id` plus two scalar sub-selects over the same uuid restricted to
`type_id = DepositLinkGeneratedByPaymentProvider`: `a` = its `amount`, `b` = its `fee`.

- No row → 400 `DepositNoTransactionUuid`.
- Latest row type is `DepositWebhookApprovedByPaymentProvider` → 400 `DepositAlreadyFinished` (the only idempotency guard).
- Latest row type is `DepositLinkGeneratedByPaymentProvider` and `a` or `b` is NULL → 500 `DepositInsufficientData`.

### 3.6 Status mapping (`UF.cpp:326-388`; enum `UFStatus.h:8-26`, strings `UFStatus.cpp:9-18`)

| `ik_inv_st` | Our `TransactionType` | `UpdateBalanceReason` | Balance effect | HTTP answer (`DepositAPI.cpp:1504-1539`) |
| --- | --- | --- | --- | --- |
| `success` | `DepositWebhookApprovedByPaymentProvider` | `DepositApproveByPp` | **credit** | 200, then `notifyBalanceUpdated(DepositApproveByPp, delta)` + `notifyBonusesUpdated` |
| `canceled` | `DepositWebhookDeclinedByPaymentProvider` | `DepositDeclineByPp` | row only | 200, `notifyBalanceUpdated(DepositDeclineByPp)` |
| `on_review` | `DepositWebhookQueuedByPaymentProvider` | `DepositQueueByPp` | row only | 200 |
| `blocked` | `DepositWebhookDispute` | `DepositQueueByPp` (TODO ZP-4355) | row only | 200 |
| `wait_accept` | `DepositWebhookAwaitFiatSent` | `DepositQueueByPp` | row only | 200 |
| `process` | `DepositWebhookAwaitFiatReceived` | `DepositQueueByPp` | row only | 200 |
| `expired` | `DepositLinkExpired` | `ExpireDepositLink` | row only | 200 |
| `new`, `chargeback`, `refunded`, `chargebacked`, `refund`, `partial_refunded`, `corrected` | — | — | none | 400 `IncorrectDepositWebhookStatus` |
| missing / unknown | — | — | none | 400 `IncorrectDepositWebhookStatus` ("invalid or empty") |

Full UF status vocabulary (strings, case-sensitive): `new, wait_accept, process, chargeback, expired, refunded, success, canceled, chargebacked, refund, partial_refunded, blocked, on_review, corrected`. `isFinal`: expired, refunded, success, canceled, chargebacked, corrected (`UFStatus.cpp:69-83`, unused by the PP). The `toInt`/`fromInt` numeric codes (`UFStatus.cpp:41-67`: new=0, wait_accept=2, …, blocked=14, on_review=15, corrected=16) are ours and unused.

### 3.7 Amounts on the webhook (`UF.cpp:390-414`)

1. `currency = CurrencyTools::fromString(ik_cur)`; `amount = (money_t)(lexical_cast<double>(ik_am) * 100)` — **truncation**, not rounding.
2. `baseCurrActualPaid = fromPaymentCurToBaseCur({RealMoney, currency}, amount)` (EUR→USD at the current rate). ServiceError → `DepositCurrencyConversionFailed` row, then 500.
3. `baseCurrActualPaid -= latestRow.fee` (`UF.cpp:403-404`).
4. `initialFunds = {latestRow.money_type, latestRow.currency, a}` — the base-currency amount recorded at link generation; `initialFeeFunds = {…, b}`.
5. `baseCurrFunds = baseCurrActualPaid - b` (`UF.cpp:411-412`) — the fee is subtracted a second time.
6. `delta = (type == Approved) ? initialFunds : baseCurrFunds` (`UF.cpp:414`).

So on `success` the player is credited **the originally requested USD amount**, regardless of `ik_am`. `ik_am` only matters for the conversion-failure path and for the non-approved rows' recorded amount.

### 3.8 Response we return

- Success: HTTP 200, empty body, `Content-Type: application/json` (`ResponseUtils.cpp:67-76`).
- `BadRequestException` → 400, body is the JSON string of the message (`DepositAPI.cpp:1541-1544`; the exception's `data` is dropped).
- Anything else → 500 `{"error":{"code":0,"description":"internal error"}}`.
- A duplicate `success` returns **400** (`DepositAlreadyFinished`); the test asserts it (`Tests:143-166`). If UF retries on non-200, it will retry until it gives up.

---

## 4. Polling / status checks

None. The only status source is the webhook.

---

## 5. Balance / DB effects

All rows go to `transaction` via `BalanceController::updateBalance` → `saveTransaction`; credits also update
`balance` and write `balance_audit` (`BalanceController.cpp:1031-1098`). `TransactionParams` positional order:
type, fee, countryTax, paymentProvider, playerPaymentMethodId, uuid, externalTransactionId, request, response,
transactionId, cardHolderName, phoneNumber, cryptoWallet, pix, documentId (`TransactionParams.h:15-31`).

| Step | Who | Row type / reason | amount (delta) | fee | request / response columns | Source |
| --- | --- | --- | --- | --- | --- | --- |
| Client asks | DepositAPI | `DepositRequestedByPlayer` / `DepositLinkGenerationByPp` | requested base funds | — | request = client body | `DepositAPI.cpp:383-391` |
| (limits/balance failure) | DepositAPI | `DepositRequestedByPlayerFailed` / `DepositLinkGenerationByPpFail` | requested | — | | `DepositAPI.cpp:327-380` |
| FX to EUR fails | PP | `DepositCurrencyConversionFailed` / `DepositCurrencyConversionFail` | requested base funds | — | request = client body, response = error text | `UF.cpp:60-93,116-120`, returned as `{"error":{code,description}}` → 500 (`DepositAPI.cpp:202-215`) |
| Back-conversion fails | PP | same | converted or fee funds | — | | `UF.cpp:166-179` |
| UF call fails | DepositAPI | `DepositLinkGenerationByPaymentProviderFailed` / `DepositLinkGenerationByPpFail` | requested | — | request = client body, response = exception text | `DepositAPI.cpp:512-538` |
| Link created | PP | `DepositLinkGeneratedByPaymentProvider` / `DepositLinkGenerationByPp` | `fromPaymentCurToBaseCur(parameters.first)` = requested USD (identity) | fee converted EUR→USD | request = the signed `ik_*` map as JSON, response = `{"body","headers"}` | `UF.cpp:181-204` |
| Then | DepositAPI | `notifyBalanceUpdated(DepositLinkGenerationByPp)`; answers `{"url","transaction_uuid"}` | | | | `DepositAPI.cpp:217-232` |
| Webhook | PP | per table 3.6 | `delta` of 3.7 | `b` (link row fee) | request = none, response = webhook body JSON, external id = `ik_trn_id` | `UF.cpp:416-438` |
| Webhook FX fails | PP | `DepositCurrencyConversionFailed` | paid funds | — | response = error text | `UF.cpp:291-324,394-401` |

`DepositApproveByPp` additionally: `updateDepositBonus`, player deposit-limit usage increment (`BalanceController.cpp:1044-1051`).

---

## 6. Settings (`payments.unityfinance.*`, `Settings.cpp:551-560`, template `config/config.local.template:398-408`)

| Key | Meaning | Used |
| --- | --- | --- |
| `base_url` | full URL of the "process" endpoint | `UF.cpp:467` |
| `checkout_id` | merchant checkout id; sent as `ik_co_id`, checked on webhook | `UF.cpp:141,280` |
| `signature_key` | **secret**: signing/verification key | `UF.cpp:150,224` |
| `deposit_description` | `ik_desc` text | `UF.cpp:144` |
| `deposit_webhook_url` | our public webhook URL, sent as `ik_ia_u` | `UF.cpp:145` |
| `request_boundary` | multipart boundary string (template value is a fixed literal) | `UF.cpp:470` |
| `result_url` | player return URL prefix, uuid appended | `UF.cpp:149` |
| `api_key` | **secret**, unused | — |
| `user_id` | unused | — |

Global: `base_real_money_currency` (USD) via `ExchangeCalculator`.

---

## 7. Nuances (easy to lose in a port)

1. Deposit currency is hard-coded EUR (`UF.cpp:102`), not `payment_provider.currency` (which happens to be EUR, id 2). The hint table must still list EUR.
2. `ik_am` is `%.2f` of a double (`UF.cpp:140`); amounts are EUR **major units with 2 decimals**, not cents.
3. Fee formula is the "gross-up" deposit formula `ceil(x/(1-r) - x)` plus the flat 35 cents, and is in EUR cents. The fee stored on the link row is converted to USD.
4. The flat fee (`deposit_fee_funds`) is in `payment_provider.currency`'s cents but added without conversion — consistent only because that currency is EUR.
5. Signature: values only (no keys), each followed by `:`, then secret; SHA-256 **raw bytes** then base64 (not hex). `ik_sign` and `is_test` excluded; key order is byte-wise.
6. On the webhook, `+`→space is applied only to 10 named fields (list in 3.4) before signing; other fields are signed as received after a single percent-decode of the whole body.
7. `ik_sign` is percent-decoded twice in total.
8. The redirect URL is the `location` header of a 302 to a POST with redirects disabled; the response body is ignored.
9. The multipart body has no terminating boundary; UF accepts it (port: a correct multipart encoder emits the terminator — verify UF still accepts).
10. `platform` decides Apple Pay vs Google Pay; default Google Pay.
11. On `success` the credit is the requested amount (link row `a`), not the paid amount; under/over-payment is not compared (UF's `on_review` is "received sum less than expected").
12. Approved webhook's row has fee `b` (USD) and the notification carries `delta`.
13. The webhook does not validate `ik_cur` against EUR nor `ik_am` against the invoice.
14. A duplicate `success` answers 400, not 200.
15. In bot/test builds, `is_test=true` swaps secret and checkout id for dummy values (`UF.cpp:224,280`).

---

## 8. Bugs and smells

| # | Where | What | Impact |
| --- | --- | --- | --- |
| 1 | `UF.cpp:403-404` then `:411-412` | Fee subtracted twice: first the latest row's `fee`, then the link row's fee `b`. | Non-approved rows (queued, expired, declined…) record an amount lower by ~2× fee; if the latest row's fee is NULL behaviour depends on sqlpp `.value()` (0). |
| 2 | `UF.cpp:414` | Approved credit = requested amount `a`; paid `ik_am` ignored. | Under-payment credited in full; over-payment lost. |
| 3 | `UF.cpp:391` | `(money_t)(double * 100)` truncates (e.g. `"10.29"` → 1028). | Off-by-one-cent recorded amounts. |
| 4 | `UF.cpp:263-267` | Idempotency only checks "latest row is Approved"; no row lock (`SELECT … FOR UPDATE`) around read-check-write. | Two concurrent `success` callbacks can both credit. A `success` after `canceled`/`expired` credits. |
| 5 | `UF.cpp:463` | TLS certificate validation disabled. | MITM can return a fake redirect URL. |
| 6 | `UF.cpp:502` | Header lookup `"location"` is case-sensitive on a JSON object built from raw header names. | Breaks if UF answers `Location:` (common). |
| 7 | `DepositAPI.cpp:1490` | Whole body percent-decoded before splitting on `&`/`=`. | Values with encoded `&`, `=` corrupt parsing; values with `%2B` in the 10 "+-fields" become spaces → signature failures. |
| 8 | `UF.cpp:584` | `ik_sign` decoded a second time. | A signature containing `%xx` after the first decode is mangled (rare). |
| 9 | `UF.cpp:586` | Non-constant-time signature comparison. | Timing side channel (low). |
| 10 | `UF.cpp:279-283` | Checkout id checked after the DB read, not before. | Minor: unsigned noise hits the DB first (signature check is before, so low). |
| 11 | `UF.cpp:470` | Boundary is a function-local `static` read once. | Settings reload not honoured. |
| 12 | `UF.cpp:472-480` | Multipart body lacks closing delimiter. | Non-conforming request; works only because UF tolerates it. |
| 13 | `DepositAPI.cpp:1541-1544` | `fireBadRequest(exception.what())` drops `BadRequestException::data`, e.g. the received status in `UF.cpp:385-386` (passed as `data`, not in the message). | Logs/answers lack the offending status. |
| 14 | `UF.cpp:342-343, 361-362, 368-369` | Dispute/AwaitFiat statuses reuse `DepositQueueByPp` (TODO ZP-4355). | Reason column ambiguous. |
| 15 | `Settings.cpp:552,560` | `api_key`, `user_id` required at startup but unused. | Dead secrets in config. |
| 16 | `swagger.yaml:6265-6266` | Declares `multipart/form-data`; handler expects urlencoded. | Spec/implementation mismatch. |
| 17 | `UF.cpp:95-113` | Configuration/data errors (no currencies, EUR not allowed, no email) are thrown as `InternalErrorException` with specific codes (`FundsInvalidCurrency`, `DepositInsufficientData`); `DepositAPI.cpp:512-537` catches every `std::exception` and re-throws `DepositPreparationFailed`. | The client always sees 500 `DepositPreparationFailed`; the specific code is lost (only the text survives in the failed row). |
| 18 | `UFStatus.cpp:41-67` | Numeric codes skip 1, 12, 13 and are unused. | Dead code; do not port. |

---

## 9. Draft typed contract (for YAML specs)

### Enums

```yaml
UfInvoiceStatus: string_enum   # ik_inv_st
  [new, wait_accept, process, chargeback, expired, refunded, success, canceled,
   chargebacked, refund, partial_refunded, blocked, on_review, corrected]
UfPaymentMethod: string_enum   # ik_payment_method
  [apay, gpay]
UfAction: string_enum          # ik_act
  [process]
```

### Operation `createInvoice` (outgoing)

- `POST {base_url}` (no path), body `multipart::UfProcessRequest`, response **302** with header `Location` (no body model).

`UfProcessRequest` (all `string` on the wire):

| Field | Type | Rule |
| --- | --- | --- |
| `ik_act` | `UfAction` | const `process` |
| `ik_am` | string, pattern `^\d+\.\d{2}$` | EUR major units |
| `ik_co_id` | string | checkout id |
| `ik_cur` | string (ISO 4217) | `EUR` |
| `ik_customer_email` | string (email) | |
| `ik_desc` | string | |
| `ik_ia_u` | string (URL) | webhook URL |
| `ik_payment_currency` | string | `EUR` |
| `ik_payment_method` | `UfPaymentMethod` | |
| `ik_pm_no` | uuid | our transaction uuid |
| `ik_result_url` | string (URL) | |
| `ik_sign` | base64 (44 chars) | 2.3 |

Response: `302`, header `Location: string (URL)`; any other status is an error.

### Callback `depositNotification` (incoming)

- `POST /unityfinance/deposit_webhook` on the callbacks server, body `application/x-www-form-urlencoded` (needs a urlencoded encoding in boxpp, or raw body + hand parsing to keep signature fidelity: the signature is over the decoded values, so the port must decode exactly as UF encodes).
- Responses: `200: none`; `400: json::Error`.

`UfDepositNotification` (all strings; every `ik_*` key received must be kept for signing — model it as the known fields plus the raw map):

| Field | Type | Required |
| --- | --- | --- |
| `ik_sign` | base64 | yes |
| `ik_pm_no` | uuid | yes |
| `ik_co_id` | string | yes |
| `ik_inv_st` | `UfInvoiceStatus` | yes |
| `ik_am` | string decimal | yes |
| `ik_cur` | string | yes |
| `ik_trn_id` | string | optional (stored as external id) |
| `ik_act`, `ik_co_prs_id`, `ik_desc`, `ik_inv_id`, `ik_inv_crt`, `ik_inv_prc`, `ik_co_rfn`, `ik_customer_email`, `ik_payment_currency`, `ik_payment_method` | string | optional |
| `ik_error_desc`, `ik_customer_address`, `ik_customer_city`, `ik_customer_country`, `ik_customer_first_name`, `ik_customer_last_name` | string | optional (in the `+`-decode list) |
