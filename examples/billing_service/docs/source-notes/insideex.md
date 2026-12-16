# InsideEx — source notes (old account_service)

Source of truth read for this note (paths relative to `services/account_service/api/` unless stated):

- `include/api/endpoints/deposit/insideex/InsideExPp.h` (51 lines), `src/api/endpoints/deposit/insideex/InsideExPp.cpp` (1008 lines)
- `include/api/endpoints/deposit/insideex/InsideExTrxStatus.h`, `src/api/endpoints/deposit/insideex/InsideExTrxStatus.cpp`
- `tests/src/tests/InsideExPpTests.cpp`
- Callers: `src/api/AccountAPI.cpp`, `src/api/endpoints/deposit/DepositAPI.cpp`, `src/api/endpoints/deposit/WithdrawalAPI.cpp`
- Helpers: `BasePp.cpp` (fee), `ExchangeCalculator.cpp`, `PaymentProviderBodies.h`, `WithdrawalApprovalLookup.cpp`, `OpenSSLTools.cpp`, `BalanceController.cpp`, `TransactionGuard.cpp`, `ApiException.cpp`, `utils/ResponseUtils.cpp`
- Settings: `src/api/Settings.cpp:562-570`, `config/config.local.template:409-418`
- Migrations: `migrations/V1.287__...insideex...sql`, `V1.304__...fourbill...sql`, `V1.313__add_payplace_payment_provider.sql`
- `swagger.yaml:6352-6380` (deposit webhook), `swagger.yaml:15220-15228` (`InsideExDepositCallbackBody`)

Note: `InsideExPp` derives from `IPaymentProvider` directly, NOT from `BasePp` (`InsideExPp.h:13`); it only calls the static `BasePp::calculateFee`.

---

## 1. Identity

| Item | Value | Source |
|---|---|---|
| Provider id | `15` (`engine::api::PaymentProvider::InsideEx`) | `engine/include/engine/api/PaymentProvider.h:26`; `InsideExPp.cpp:59-62` |
| DB name | `InsideEx` (`payment_provider.name`) | `V1.287...sql:3-4`; `engine/src/PaymentProvider.cpp:39,69` |
| Provider currency (`payment_provider.currency`) | `11` = `ARS` (currency row created in the same migration: `(11,'ARS','$')`) | `V1.287...sql:1,4` |
| Payment method | Not named in code. Deposit = hosted pay page (`pay_url`); withdrawal = payout to `pocket_address` (filled from the player's *card number* field) | `InsideExPp.cpp:866-874, 924-932` |
| Processing currency | ARS only, hard-coded for both directions | `InsideExPp.cpp:140` (deposit), `:716` (withdrawal), `:579` (withdrawal webhook) |
| Player-facing (base) currency | `Settings::getBaseRealMoneyCurrency()` (USD in practice; hints row for currency 3) | `ExchangeCalculator.cpp:183-199` |
| Deposit | Yes: create pay link + deposit callback | `InsideExPp.cpp:75-268, 270-481` |
| Withdrawal | Yes: create payout + withdrawal callback | `InsideExPp.cpp:697-856, 483-695` |
| PRM approve hooks | `approveWithdrawalByPrm`, `approveDepositByPrm` are stubs returning `{}` | `InsideExPp.cpp:64-73` |
| Polling | None | — |
| Country | `payment_provider_per_country (15, 11, null)` — country id 11 = Argentina (11th row of the country insert) | `V1.313...sql:53`; `V1.001__account.db.sql:39` |
| QA source type | `player_source_type (13, 'InsideExQA')` | `V1.287...sql:23` |
| Current state | **Deactivated and archived** (`active = 0, archived_at = now()`), superseded by `FourBillARS` (id 17, identical fee ratios) | `V1.304...sql:2-3, 22-23` |

### Migrations

- `V1.287__add_insideex_payment_provider_and_argentian_peso_currency.sql`
  - `currency (11, 'ARS', '$')` (line 1)
  - `payment_provider (15, 'InsideEx', currency 11, deposit_fee_ratio 0.07, deposit_fee_funds 0, withdrawal_fee_ratio 0.035, withdrawal_fee_funds 0, logo '')` (lines 3-4)
  - `hints_per_currency_per_payment_provider` (lines 6-21):
    - `(15, 3 /*USD*/, min_deposit 200, max_deposit 860000, default_deposit 200, deposit_hints [200,500,1000,2500,5000,10000,20000,25000,30000,40000,50000,60000,70000,80000,90000,100000], withdrawal_steps [500], max_withdrawal 860000, default_withdrawal 1500, withdrawal_hints [500,1500,3000,5000,10000,20000])`
    - `(15, 11 /*ARS*/, 1, 500000, 1, '[]', '[1]', 5000000, 1, '[]')`
    - All amounts are minor units (cents).
  - `player_source_type (13, 'InsideExQA')` (line 23)
  - also archives provider 14 (UnityFinance) (line 25) — unrelated side effect.
- `V1.304__add_new_argentina_fourbill_pament_method.sql:22-23` — `update payment_provider set active = 0, archived_at = now() where name = 'InsideEx'`.
- `V1.313__add_payplace_payment_provider.sql:53` — `payment_provider_per_country (15, 11, null)` (active for country 11).

The hints table matters at runtime: `ExchangeCalculator::getPaymentProviderCurrencies` returns the set of `currency_id`s from `hints_per_currency_per_payment_provider` for the provider (`ExchangeCalculator.cpp:201-213`), and the code requires ARS to be in it (`InsideExPp.cpp:141, 717`).

---

## 2. Outgoing calls to InsideEx

Both calls share `prepareRequest` (`InsideExPp.cpp:999-1007`) and the same response handling. HTTP client: cpprestsdk `web::http::client::http_client`, one new client per call.

### Common transport

- Method: `POST` (`InsideExPp.cpp:1001`).
- URL: `Settings.insideex.base_url + <path setting>`, the full URL is passed as the client base URI and the request has no extra path (`:880`, `:938`).
- Headers (`:1003-1004`):
  - `x-api-key: <payments.insideex.api_key>` — raw key, no prefix.
  - `Content-Type: application/json`.
  - cpprest adds its default `User-Agent`; no `Accept` header is set.
- Body: `requestBody.dump()` of an `nlohmann::json` (`json_t` = `nlohmann::json`, std::map-backed ⇒ **keys serialized in alphabetical order**, compact, no whitespace) (`:1002`; `games/engine/include/engine/game/utils/Util.h:68`).
- No request signature. Authentication is the `x-api-key` header only. (The same key is used as the callback-signature secret, see §3.)
- TLS: **certificate validation disabled** (`config.set_validate_certificates(false)`, `:876-877`, `:934-935`).
- Timeouts: none configured ⇒ cpprest default (30 s). Retries: none.
- Blocking: `.get()` on the task, on the request thread (`:885`, `:943`).

### Response handling (identical for both, `:882-907`, `:940-965`)

1. `responseBody` is built BEFORE the status check:
   - if `Content-Type` contains `text/html` ⇒ `{"description": <full body string>}`;
   - else ⇒ `json_t::parse(body.substr(0, 8126))` (comment says the HTML is too long to record — but the truncation is applied to the JSON branch, see Bugs).
2. If status ≠ `201 Created` ⇒ throws `BadRequestException(DepositPreparationFailed | WithdrawalPreparationFailed, "response code: '<code>', reason: '<reason>', response body: '<json>'")` (`:891-896`, `:949-954`).
3. Any `std::exception` inside the block (network error, JSON parse error, the non-201 exception above) is converted to `InternalErrorException(<code>, "InsideEx deposit|withdrawal preparation error", {"response": exception.what(), "request": requestBody})` (`:898-903`, `:956-961`). So the caller sees the error **text**, never the structured response (on non-201 the response JSON is only embedded inside the message string).
4. `catch (...)` ⇒ `InternalErrorException(..., "InsideEx deposit preparation unknown error")` (withdrawal says "deposit" too, `:964`).

### 2.1 Create deposit (pay link)

`InsideExPp::createDepositTransaction` (`InsideExPp.cpp:859-916`).

- URL: `{payments.insideex.base_url}{payments.insideex.deposit_url}`; template `deposit_url` = `/api/transaction/merchant/createTransaction` (`config.local.template`).
- Request body (wire order is alphabetical because of `json_t`):

```json
{
  "data": {
    "amount": "12345.67",
    "callback_url": "<payments.insideex.deposit_webhook_url>",
    "currency": "ARS",
    "customer_id": "123456",
    "fields": {
      "first_name": "<from client request>",
      "last_name": "<from client request>",
      "notation": "<payments.insideex.deposit_description>"
    },
    "order_id": "<our transaction uuid>",
    "redirect_url": "<payments.insideex.result_url><our transaction uuid>"
  }
}
```

| Field | Type on wire | Computation | Source |
|---|---|---|---|
| `data.amount` | string, 2 decimals, `.` separator | `boost::format("%1$.2f") % (totalDepositFunds.getAmount() / 100.0)`; `totalDepositFunds` = ARS cents of (converted amount + deposit fee), see §5 | `:866`, `:154-156` |
| `data.callback_url` | string | `Settings::getInsideExDepositWebhookUrl()` (template `$API_PUBLIC_HOST/public/insideex/deposit_webhook`) | `:867` |
| `data.currency` | string ISO code | `CurrencyTools::toString(ARS)` ⇒ `"ARS"` | `:868` |
| `data.customer_id` | **string** | `std::to_string(playerId)` | `:869` |
| `data.order_id` | string (UUID) | our transaction uuid (`transactionInfo.second`, generated in `DepositAPI.cpp:310`) | `:870` |
| `data.redirect_url` | string | `result_url + uuid`; template `result_url` = `$WEBSITE_ADDRESS/depositresult?order_id=` | `:871` |
| `data.fields.first_name` | string | request body `first_name`, must be non-empty else 400 `DepositInsufficientData` "No first name provided" | `:81-85`, `:872` |
| `data.fields.last_name` | string | request body `last_name`, must be non-empty else 400 | `:87-91`, `:873` |
| `data.fields.notation` | string | `Settings::getInsideExDepositDescription()` (template "Deposit to PokerCasta") | `:874` |

- Expected response: HTTP **201**, JSON object. Fields read:
  - `pay_url` (string) — required; if missing ⇒ `BadRequestException(DepositPreparationFailed, "no redirect url retrieved! response body: '...'")` (`:909-913`). Returned to the client as `url` (`:267`).
  - `transaction_id` (string) — optional; stored as `external transaction id` on the `DepositLinkGeneratedByPaymentProvider` row (`:253`).
- The whole request JSON and response JSON are stored on the transaction row (`request_to_payment_provider`, `payment_provider_response`) (`:254-255`).

### 2.2 Create payout (withdrawal)

`InsideExPp::createWithdrawalTransaction` (`InsideExPp.cpp:919-968`). Called from `requestWithdrawal` (`:808`), which is only invoked from `AccountAPI::finalizeWithdrawalApproval` after a PRM / risk-manager approval (`WithdrawalAPI.cpp:1380-1420`).

- URL: `{base_url}{withdrawal_url}`; template `withdrawal_url` = `/api/payout/merchant/create`.
- Request body — **flat, no `data` wrapper** (unlike deposit):

```json
{
  "amount": "12345.67",
  "callback_url": "<payments.insideex.withdrawal_webhook_url>",
  "currency": "ARS",
  "customer_id": 123456,
  "full_name": "<card holder name>",
  "ipn": "<document id>",
  "order_id": "<withdrawal uuid>",
  "pocket_address": "<card number field>",
  "redirect_url": "<result_url><withdrawal uuid>"
}
```

| Field | Type on wire | Computation | Source |
|---|---|---|---|
| `amount` | string `%.2f` | `(convertedARS.cents - feeFunds.cents) / 100.0` — see the unit bug in §8 | `:924`, `:801-803` |
| `callback_url` | string | `Settings::getInsideExWithdrawalWebhookUrl()` (template `$API_PUBLIC_HOST/public/insideex/withdrawal_webhook`) | `:925` |
| `currency` | string | `"ARS"` | `:926` |
| `customer_id` | **integer** (JSON number; deposit sends a string) | `withdrawalParameters.getPlayerId()` | `:927` |
| `order_id` | string | withdrawal lifecycle uuid (`transactionInfo.second` of the approval row; same uuid as the player's request) | `:928` |
| `redirect_url` | string | `result_url + uuid` (the deposit result page URL is reused) | `:929` |
| `ipn` | string | `withdrawalParameters.getDocumentId()` (Argentine tax id — CUIT/CUIL — presumably) | `:930` |
| `pocket_address` | string | `withdrawalParameters.getCardNumber()` — NOT `getCbuCvu()` even though `WithdrawalParameters` carries `m_CbuCvu` (`WithdrawalAPI.cpp:1395`) | `:931` |
| `full_name` | string | `withdrawalParameters.getCardHolderName()` | `:932` |

- Expected response: HTTP **201**, JSON. Field read: `payout_id` (string) → stored as external transaction id of the `WithdrawalRequestApprovedByPaymentProvider` row (`:841`). No other field is validated (no "pay_url"-like presence check).

---

## 3. Incoming callbacks

Two routes, both `POST`, both `BodyValidator` (body must parse as JSON into `json_t`, else 400 `{"error":"body is not a valid json: ..."}`) (`AccountAPI.cpp:1150, 1174`; `AccountAPI.cpp:511-532`). No auth beyond the signature.

### Wire envelope (both callbacks) — IMPORTANT

The handlers require the HTTP body to be `{"data": "<STRING containing JSON>"}` and then parse that string:

- `DepositAPI.cpp:1561-1567`: `if (!body.contains("data")) 400 "missing main 'data' field"`; `json_t::parse(body["data"].get<std::string>())`.
- `WithdrawalAPI.cpp:1933-1940`: same.

The inner (parsed) JSON is what the provider class receives:

```json
{
  "data": { "amount": "321.0000000000", "currency": "ARS", "customer_id": "99999999",
            "fee": "7.0000000000", "order_id": "<uuid>", "status": "PENDING",
            "transaction_id": "U2FsdGVkX1/...", "amount_init": "...", "amount_uah": "...",
            "amount_usdt": "...", "close_date": "2025-04-28T10:13:47.080Z", "course": "1224.0000000000",
            "fee_usdt": "...", "start_date": "..." },
  "signature": "<64 lowercase hex>"
}
```

(sample shape from `InsideExPpTests.cpp:84-103`; the swagger model `InsideExDepositCallbackBody` declares `data` as a *string* "stringified json object representation", `swagger.yaml:15220-15228`; the test sends it that way, `InsideExPpTests.cpp:64-65`). Whether the real provider double-encodes like this is not provable from the code — see §8. Because the inner JSON is parsed into `json_t` (sorted map), the original key order is lost before signature verification; the signature algorithm sorts keys anyway (below).

### Signature verification (both callbacks)

`createInsideExSignature` / `checkInsideExSignature` (`InsideExPp.cpp:970-997`):

1. Require top-level `data` (else 400 `DepositInsufficientData` "no 'data' field..."), `:977-980`. (The callers check this earlier too, `:272-275`, `:485-488`.)
2. Build a JSON **array** `[ <payload.data object>, "<api_key>" ]` (`:982-985`).
3. Serialize with `nlohmann::json::dump()` — compact (`,` and `:` without spaces), object keys **sorted ascending (byte order)** because `json_t` is std::map based, strings UTF-8 unescaped except JSON-mandatory escapes, `/` NOT escaped.
4. Remove **every** whitespace char (`std::isspace`) from the whole string — including whitespace inside string values and inside the key (`:987-994`).
5. SHA-256 of the bytes, hex-encode (boost `hex` ⇒ uppercase), then lowercase (`:996`; `OpenSSLTools.cpp:160-173`).
6. Compare with top-level `signature` string, exact, non-constant-time (`:972`).

Secret = `payments.insideex.api_key` — the same value sent as `x-api-key` (`:290`, `:496`, `:1003`).

Verified: this algorithm reproduces the vector in `InsideExPpTests.cpp:82-109` (sorted keys, compact array `[data,key]`, whitespace stripped, sha256 lowercase hex).

Equivalent pseudo-code for the port:

```
canonical = json_dumps([payload["data"], api_key], sort_keys=True, separators=(",", ":"), ensure_ascii=False)
canonical = remove_all_whitespace(canonical)
expected  = lower(hex(sha256(utf8(canonical))))
ok        = (payload["signature"] == expected)
```

Fidelity caveat: re-serialization means numbers are re-printed by nlohmann (e.g. `321.0` vs `321`); today all observed values are strings so this is moot, but a port should canonicalize the same way (or verify against raw bytes if the provider documents that).

Test hook (only when compiled with `__ALLOW_BOTS__`): deposit callback with top-level `"is_test": "true"` is verified with the literal secret `"DummySecretKey"` (`:283-290`). `is_test` is outside `data` so it does not affect the hash. The withdrawal callback has no test hook (`:496`).

### 3.1 Deposit callback — `POST /public/insideex/deposit_webhook`

Route `AccountAPI.cpp:1150` → `AccountAPI::processInsideExDepositWebhook` (`DepositAPI.cpp:1555-1630`) → `InsideExPp::processDepositWebhook` (`InsideExPp.cpp:270-481`).

Steps in `processDepositWebhook`:

1. `data` present, `signature` non-empty (400 code 0 otherwise), signature check (400 "failed signature check") (`:272-293`).
2. `transactionUuid = data.order_id` (`:295`).
3. Query (`:297-317`): latest `transaction` row by `uuid` (`ORDER BY id DESC LIMIT 1`), selecting id, player_id, type_id, money_type_id, currency_id, amount, fee, player_payment_method_id, payment_provider_id, plus scalar subquery `a = (SELECT fee FROM transaction WHERE uuid = ? AND type_id = DepositLinkGeneratedByPaymentProvider)` — the fee recorded when the link was generated (base-currency cents).
4. No row ⇒ 400 `DepositNoTransactionUuid` (`:319-322`). Latest row type = `DepositWebhookApprovedByPaymentProvider` ⇒ 400 `DepositAlreadyFinished` "transaction is already finished" (`:324-328`). Latest is the link row and `a` is NULL ⇒ 500 `DepositInsufficientData` "No fee amount found" (`:330-333`).
5. `externalTransactionId = data.transaction_id` (`:336`). `bodies = formPaymentProviderBodies(payload)` — the whole inner payload `dump()`ed into BOTH `request_to_payment_provider` and `payment_provider_response` (`:341`; `PaymentProviderBodies.h:15-19`).
6. Status mapping (`:378-434`), see table.
7. `currency = CurrencyTools::fromString(data.currency)`; `amount = (money_t)(lexical_cast<double>(data.amount) * 100)` — truncation toward zero (`:436-438`).
8. Convert paid funds to base currency at the **current** rate (`ExchangeCalculator::fromPaymentCurToBaseCur`, `lrint(amount*100)` rounding inside, `ExchangeCalculator.cpp:178`). On failure: writes `DepositCurrencyConversionFailed` row (reason `DepositCurrencyConversionFail`, no balance change) and throws 500 (`:440-447`, lambda `:343-376`).
9. `delta = baseCurrPaid - a` (initial fee) (`:449-451`). This is computed and written for **every** mapped status, not just PAID.
10. One `updateBalance` in its own `TransactionGuard` with `TransactionParams{type, fee = a, provider = InsideEx, uuid, external id = data.transaction_id, request = bodies, response = bodies}` and `UpdateBalanceParams{reason, delta}` (`:453-475`).
11. Returns `{transaction_type, player_id, transaction_uuid, delta}` (`:477-480`).

Handler post-processing (`DepositAPI.cpp:1572-1620`):

| Provider `data.status` | Our transaction type | UpdateBalanceReason | Balance effect | Handler action / HTTP |
|---|---|---|---|---|
| `PAID` | `DepositWebhookApprovedByPaymentProvider` | `DepositApproveByPp` | **credit** `delta` to available, deposit bonus update, deposit-limit usage increment (`BalanceController.cpp:328-331, 1031-1060`) | `notifyBalanceUpdated(DepositApproveByPp, delta)` + `notifyBonusesUpdated`; 200 empty body |
| `CANCELED` | `DepositWebhookDeclinedByPaymentProvider` | `DepositDeclineByPp` | none (row only, `BalanceController.cpp:259, 279-296`) | `notifyBalanceUpdated(DepositDeclineByPp)`; 200 |
| `PENDING` | `DepositWebhookAwaitFiatSent` | `DepositQueueByPp` | none | 200 |
| `PROCESSING` | `DepositWebhookAwaitFiatReceived` | `DepositQueueByPp` | none | 200 |
| `EXPIRED` | `DepositLinkExpired` | `ExpireDepositLink` | none | 200 |
| `DISPUTE` | `DepositWebhookDispute` | `DepositQueueByPp` | none | 200 |
| `CONFIRMED` (valid enum, withdrawal-only) | — | — | — | falls to `default:` ⇒ `BadRequestException(code, msg, statusStr)` whose ctor throws a JSON exception ⇒ **500** (§8) |
| empty / unknown / literal `"Invalid"` | — | — | — | 400 `IncorrectDepositWebhookStatus` "payment status is invalid or empty" |

Status strings are case-sensitive uppercase (`InsideExTrxStatus.cpp:19-29`).

Responses we return:
- Success: 200, empty body, `Content-Type: application/json` (`fireOkResponse(request, writer)`, `ResponseUtils.cpp:68-76`).
- `BadRequestException`: 400, body = JSON **string** of the message (e.g. `"failed signature check"`) — `fireBadRequest(request, writer, exception.what())` (`DepositAPI.cpp:1618-1621`).
- Other: 500 `{"error":{"code":0,"description":"internal error"}}` (`ResponseUtils.cpp:7-18`).

Idempotency: the only guard is "latest row by uuid is `DepositWebhookApprovedByPaymentProvider`". No row lock, no unique constraint, no check of `payment_provider_id`/type of the found row, no amount-vs-requested check. A repeated PAID is rejected with 400 (test `InsideExPpTests.cpp:147`); concurrent duplicates race (§8).

### 3.2 Withdrawal callback — `POST /public/insideex/withdrawal_webhook`

Route `AccountAPI.cpp:1174` → `AccountAPI::processInsideExWithdrawalWebhook` (`WithdrawalAPI.cpp:1927-2009`) → `InsideExPp::processWithdrawalWebhook` (`InsideExPp.cpp:483-695`). Not in swagger.

Steps:

1. `data`, `signature`, signature check with the real key (no test mode) (`:485-499`).
2. `transactionUuid = data.order_id` (`:501`). Latest row by uuid (`:505-516`); none ⇒ 400 `WithdrawalNoTransactionUuid`; latest type `WithdrawalWebhookApprovedByPaymentProvider` ⇒ 400 `WithdrawalAlreadyFinished` (`:518-525`).
3. `getLatestWithdrawalApprovalAmounts(uuid)`: latest row of type `WithdrawalApprovedByPrm` or `WithdrawalApprovedByRiskManager` → `{amount, fee}`; none ⇒ 500 `WithdrawalInsufficientData` "No initial withdrawal amount found" (`:527-531`; `WithdrawalApprovalLookup.cpp:11-33`).
4. Status mapping (`:533-573`), see table.
5. `externalTransactionId = data.payout_id`; `amount = (money_t)(lexical_cast<double>(data.amount) * 100)`; currency hard-coded `ARS` ("No currency data from callback :/") (`:575-579`).
6. `feeAmount = latestRow.fee.value()` (`:582`).
7. Converts `{ARS, amount}` to base currency only as a sanity check — **the converted value is not used for the balance delta**, only its money config (`:623-631`). Conversion failure ⇒ `WithdrawalConversionToPaymentProviderCurrencyFailed` row with reason `WithdrawalCurrencyToPpCurrencyConversionFail` (this reason *refunds*, `BalanceController.cpp:311, 1258-1290`) and 500.
8. `updateBalance(type, fee = feeAmount, uuid, payout_id, bodies, bodies; reason, delta = {base, withdrawalApproval.amount})` (`:633-694`; the approved and non-approved branches are byte-identical).

| Provider `data.status` | Our transaction type | UpdateBalanceReason | Balance effect | Handler / HTTP |
|---|---|---|---|---|
| `CONFIRMED` | `WithdrawalWebhookApprovedByPaymentProvider` | `WithdrawalApproveByPp` | `pending_withdrawal -= approval.amount + feeAmount` (throws if pending is smaller) (`BalanceController.cpp:343-353, 1315-1350`) | notify `WithdrawalApproveByPp`; 200 body `null` |
| `CANCELED` | `WithdrawalWebhookDeclinedByPaymentProvider` | `WithdrawalWebhookDeclineByPp` | refund: `available += approval.amount`, `pending -= approval.amount` (`withdrawalCancel`, `UpdateBalanceParams` fee/tax are empty) | notify `WithdrawalWebhookDeclineByPp`; 200 `null` |
| `PENDING` | `WithdrawalWebhookQueuedByPaymentProvider` | `WithdrawalWebhookQueueByPp` | none (row only) | notify `WithdrawalWebhookQueueByPp`; 200 `null` |
| `EXPIRED` | `DepositLinkExpired` (sic) | `ExpireDepositLink` | none — **money stays in pending** (§8) | 200 `null` |
| `PROCESSING`, `PAID`, `DISPUTE` | — | — | — | `default:` ⇒ `BadRequestException(..., status)` ctor throws ⇒ **500** |
| empty/unknown | — | — | — | 400 `IncorrectWithdrawalWebhookStatus` |

Response bodies: success `fireOkResponse(request, writer, json_t{})` ⇒ HTTP 200 with body `null` (`WithdrawalAPI.cpp:1958-1979`); `BadRequestException` ⇒ 400 with the exception's JSON `{"error":{"code":..,"description":..}}` (`:1990-1993`); `InternalErrorException` ⇒ 500 with its JSON (detailed) (`:1994-1997`); other ⇒ 500 generic.

Idempotency: only "latest row is approved". A repeated `CANCELED` refunds again (§8).

---

## 4. Polling / status checks

None. InsideEx relies entirely on callbacks. `InsideExTrxStatusTools::isFinal/toInt/fromInt` exist but are unused (only `fromString` is called, `InsideExPp.cpp:379, 533`).

---

## 5. Balance / DB effects per step

All rows go to `transaction` via `BalanceController::updateBalance` → `saveTransaction` (columns used: player, amount (= delta), money type, currency (of delta), `type_id`, `fee`, `payment_provider_id`, `player_payment_method_id`, `uuid`, external transaction id, `request_to_payment_provider`, `payment_provider_response`, pix, document id). Balance mutations go to the balance table through `BalanceStorageMysqlImpl::updateBalance(amountDelta, inPlayDelta, reservedDelta, pendingWithdrawalDelta)` plus audit.

### Deposit request (`DepositAPI.cpp:303-575` + `InsideExPp.cpp:75-268`)

0. Caller (`requestDepositImpl`): generates uuid, locks player row, checks balance exists and deposit limits, writes `DepositRequestedByPlayer` (reason `DepositLinkGenerationByPp`, no balance effect), commits (`DepositAPI.cpp:310-391`). Then dispatches to `InsideExPp{db}.requestDeposit(body, playerId, {baseFunds, provider}, {txId, uuid}, X-Real-Ip)` (`:438-441`).
1. Validate `first_name`/`last_name` from the client body (`InsideExPp.cpp:81-91`).
2. Require hints table to contain ARS (`:133-144`) else `InternalErrorException(FundsInvalidCurrency, ..., {})` (see §8 on that `{}`).
3. `convertedFunds = base → ARS` (`ExchangeCalculator::fromBaseCurToPaymentCur`, requires input in base currency, rounds with `lrint`). Fail ⇒ row `DepositCurrencyConversionFailed` (reason `DepositCurrencyConversionFail`, delta = base funds, request = client body, response = error text) + throw 500 (`:146-152`).
4. `feeFunds = BasePp::calculateFee(db, convertedARS, isDeposit=true, InsideEx)` — `ceil(x/(1-0.07) - x)` in ARS cents, plus `deposit_fee_funds` (0) (`BasePp.cpp:61-78`). `total = convertedARS + fee` (`:154-156`).
5. `baseCurrFunds = fromPaymentCurToBaseCur(parameters.first)` — identity (input is already base); `baseCurrFeeFunds = ARS fee → base` (`:158-172`).
6. HTTP create (§2.1). ServiceError handling (`:216-240`):
   - `BadRequestException` (only "no pay_url" reaches here) ⇒ rethrown ⇒ caught in `requestDepositImpl` as `std::exception` ⇒ row `DepositLinkGenerationByPaymentProviderFailed` (reason `DepositLinkGenerationByPpFail`, request = client body, response = message) and 500 `DepositPreparationFailed` (`DepositAPI.cpp:527-551`).
   - `InternalErrorException` (network / non-201 / parse) ⇒ `depositCreationFail`: row `DepositLinkGenerationByPaymentProviderFailed`, fee = base fee, reason `DepositRequestByPlayerFail`, delta = base funds, request = our request JSON, response = response or error text; returns `{"error":{code DepositPreparationFailed, description "failed to create Fourbill deposit transaction: ..."}}` ⇒ caller turns it into 500 (`InsideExPp.cpp:174-207, 226-232`; `DepositAPI.cpp:201-213`).
7. Success ⇒ row `DepositLinkGeneratedByPaymentProvider`, **fee = base-currency fee cents**, reason `DepositLinkGenerationByPp` (no balance change), delta = base funds, external id = response `transaction_id`, request/response JSON stored (`:242-265`). This row's `fee` is what the callback subtracts later.
8. Client response: `{"url": pay_url, "transaction_uuid": uuid}`; caller also `notifyBalanceUpdated(DepositLinkGenerationByPp)` (`DepositAPI.cpp:217-233`).

### Deposit callback — see table §3.1. Only `PAID` changes balance (credit). All statuses write a row whose `amount` = `baseCurr(paid) - linkFee` and `fee` = link fee.

### Withdrawal

0. Player request (`requestWithdrawalByPlayerV2`) reserves the requested funds: `available -= funds`, `pending += funds` (fee is *included* in `funds`, no separate fee reserved) (`WithdrawalAPI.cpp:743-795`; `BalanceController.cpp withdrawalRequestByPlayer`).
1. PRM approval (`approveWithdrawalByPrmV2`, `WithdrawalAPI.cpp:1688-1804`) or risk-manager approval (`reviewWithdrawalByRiskManager`, `:827-1000`) opens a `TransactionGuard`, locks the latest row `FOR UPDATE`, writes `WithdrawalApprovedByPrm`/`...ByRiskManager` (no balance effect), then calls `finalizeWithdrawalApproval` → `InsideExPp::requestWithdrawal` **inside that open DB transaction** (the HTTP call happens while the row lock is held).
2. In `requestWithdrawal` (`InsideExPp.cpp:697-856`):
   - ARS must be in the hints table (`:708-721`).
   - `convertedFunds = base → ARS`; fail ⇒ row `WithdrawalConversionToPaymentProviderCurrencyFailed` (reason `WithdrawalCurrencyToPpCurrencyConversionFail` ⇒ **refund**) and throw (`:723-764`).
   - `feeFunds = calculateFee(db, funds /*BASE currency*/, isDeposit=false)` = `ceil(x - x/1.035)` base cents (`:801`).
   - `totalWithdrawalFunds = convertedARS - feeFunds` (unit mix, §8) (`:802-803`).
   - HTTP create payout (§2.2).
   - `InternalErrorException` ⇒ `withdrawalCreationFail` row `WithdrawalRequestDeclinedByPaymentProvider` (reason `WithdrawalRequestDeclineByPp` ⇒ `withdrawalCancel` ⇒ refund `funds`), then returns a JSON **array** `["error", "failed to create InsideEx withdrawal transaction: ..."]` (`:810-820`) — see §8 for what the caller does with it.
   - other `std::exception` ⇒ `withdrawalCreationFail` and returns its object `{"error":{...}}` (`:821-824`).
   - Success ⇒ row `WithdrawalRequestApprovedByPaymentProvider`, fee = base fee, reason `WithdrawalRequestApproveByPp` (row only), delta = base funds, external id = `payout_id`, pix/documentId copied, request/response JSON stored; returns `{"withdrawal_info": "withdrawal requested succesfully"}` (`:830-855`).
   - Inner `TransactionGuard`s do not own the transaction (outer guard is active), so their `commit()` is a no-op (`TransactionGuard.cpp:4-11, 31-37`); everything commits or rolls back with the caller.
3. Caller (`WithdrawalAPI.cpp:1399-1418`): if `withdrawalInfo.contains("error")` ⇒ 500 detailed, no commit ⇒ **whole transaction rolled back** (approval row + provider rows). Else commit, `notifyBalanceUpdated(WithdrawalRequestApproveByPp, card holder, phone, wallet, pix, document id)`, 200 with `withdrawalInfo`.
4. Callback — see table §3.2.

---

## 6. Settings

`Settings.cpp:562-570`, keys under `payments.insideex` (`config.local.template:409-418`). Never copy secret values.

| Key | Getter | Meaning | Template value |
|---|---|---|---|
| `api_key` | `getInsideExApiKey()` | **Secret.** Sent as `x-api-key`; also the HMAC-less SHA-256 signing secret for callbacks | env `POKERCASTA_INSIDEEX_API_KEY` |
| `base_url` | `getInsideExBaseUrl()` | API origin | env `POKERCASTA_INSIDEEX_API_BASE_URL` |
| `deposit_url` | `getInsideExDepositUrl()` | path for create deposit | `/api/transaction/merchant/createTransaction` |
| `withdrawal_url` | `getInsideExWithdrawalUrl()` | path for create payout | `/api/payout/merchant/create` |
| `deposit_description` | `getInsideExDepositDescription()` | `data.fields.notation` | `Deposit to PokerCasta` |
| `deposit_webhook_url` | `getInsideExDepositWebhookUrl()` | `data.callback_url` for deposits | `$API_PUBLIC_HOST/public/insideex/deposit_webhook` |
| `withdrawal_webhook_url` | `getInsideExWithdrawalWebhookUrl()` | `callback_url` for payouts | `$API_PUBLIC_HOST/public/insideex/withdrawal_webhook` |
| `result_url` | `getInsideExResultUrl()` | prefix; uuid appended; `redirect_url` for both | `$WEBSITE_ADDRESS/depositresult?order_id=` |

Indirect settings: `payments.general.real_money_currency` (base currency), exchange-rate cache TTL `payments.general.cache_ttl_in_seconds`, `payments.general.fixed_rates.uah_to_usd_rate` (not relevant to ARS) (`Settings.cpp:425-444`). DB-held settings: `payment_provider.{deposit_fee_ratio, deposit_fee_funds, withdrawal_fee_ratio, withdrawal_fee_funds, active, archived_at}`, `hints_per_currency_per_payment_provider` rows, `payment_provider_per_country`.

---

## 7. Nuances (easy to lose in a port)

1. **Callback envelope is double-encoded**: HTTP body `{"data": "<json string>"}`; the string holds `{"data": {...}, "signature": "..."}` (`DepositAPI.cpp:1566`, `WithdrawalAPI.cpp:1939`).
2. **Signature canonicalization**: JSON array `[data, api_key]`, keys sorted, compact, **all whitespace stripped (even inside values)**, SHA-256, lowercase hex. Same key as the outbound `x-api-key`.
3. Deposit request body is wrapped in `data` with nested `fields`; payout body is flat.
4. `customer_id` is a string in deposits and a number in payouts.
5. Amounts on the wire are decimal strings with exactly 2 decimals (`%.2f`), built from cents / 100.0 (double). Callback amounts arrive with 10 decimals (`"321.0000000000"`), parsed via double and truncated (`* 100` then cast).
6. Success status for both creates is exactly **HTTP 201**; 200 is treated as failure.
7. Non-JSON HTML error pages are captured as `{"description": body}`.
8. `redirect_url = result_url + uuid`; the result URL ends with `?order_id=` so the uuid becomes the query value. Payouts reuse the deposit result URL.
9. Deposit names (`first_name`, `last_name`) come from the client request, not from the player record.
10. Deposit amount sent = converted ARS + fee where the fee is grossed-up `x/(1-r) - x` with `ceil` in ARS cents (`BasePp.cpp:65-66`); the fee stored on the link row is that fee converted back to base currency.
11. Credited amount on PAID = `toBase(callback.amount at callback-time rate) - linkFee(base)`. The provider-reported amount is trusted (test `InsideExPpTests.cpp:114-146` deliberately pays 800 for a 500 request and expects 800 credited). Rate drift between link and callback changes the credited amount.
12. Every deposit callback status writes a `transaction` row whose `amount` is the computed delta (even for PENDING/EXPIRED), so "latest row" changes on each callback — this is what the idempotency check relies on.
13. Withdrawal callback: balance delta = latest PRM/RM **approval amount** (base), not the callback amount; callback amount is only parsed and converted as a sanity check; `fee` = the latest row's `fee` column.
14. Withdrawal callback currency is assumed ARS (no field in payload).
15. Status strings: `PENDING, PROCESSING, PAID, EXPIRED, CANCELED, DISPUTE, CONFIRMED` (note American `CANCELED`). `PAID` = deposit success, `CONFIRMED` = payout success (`InsideExTrxStatus.h:8-19`).
16. `pocket_address` gets the player's card-number field; `ipn` gets the document id; `full_name` the card-holder name.
17. The payout HTTP call happens inside the PRM approval DB transaction (row lock held during the call); on any error the approval itself is rolled back.
18. TLS verification is disabled for InsideEx calls.
19. Test mode (`is_test`) exists only in `__ALLOW_BOTS__` builds: returns pay URL `DummyRedirectUrl` without calling the provider and accepts deposit callbacks signed with `DummySecretKey`.
20. Responses to InsideEx: deposit success = 200 empty body; withdrawal success = 200 body `null`; errors are 400/500 JSON — any retry semantics on InsideEx's side are unknown from code.

---

## 8. Bugs and smells

| # | Where | What is wrong | Impact |
|---|---|---|---|
| B1 | `InsideExPp.cpp:801-803` | Withdrawal fee is computed on `funds` (**base currency**, e.g. USD cents) and subtracted from `convertedFunds` (**ARS cents**). | Payout fee is effectively not deducted (a few USD cents removed from an ARS amount); merchant absorbs ~3.5%. The fee stored on the row is in base currency, so records disagree with what was sent. |
| B2 | `InsideExPp.cpp:817-819` | On `InternalErrorException` returns `json_t{"error", "..."}` — a 2-element **array**, not an object. `finalizeWithdrawalApproval` checks only `withdrawalInfo.contains("error")` (`WithdrawalAPI.cpp:1400`), which is `false` for arrays. | After a failed payout (network error, non-201): the decline/refund row written by `withdrawalCreationFail` AND the approval row are **committed**, the player gets a `WithdrawalRequestApproveByPp` notification, PRM gets HTTP 200 with `["error", ...]`. The other error path (`:821-824`) returns an object ⇒ rollback. Inconsistent outcomes for the same failure class. |
| B3 | `InsideExPp.cpp:239` | Same array bug for deposits (`catch (...)`). Caller `DepositAPI.cpp:201` misses it, then `value("url", "")` on an array throws ⇒ 500 with no failure row. | Low (only non-`std::exception` throws). |
| B4 | `InsideExPp.cpp:431-432`, `:570-571`; `ApiException.cpp:10-14` | 3-arg `BadRequestException(code, msg, data)` does `m_Data.insert(data.begin(), data.end())`; `data` is a string (`statusStr`) / integer (`status`), so nlohmann throws `invalid_iterator.202` inside the constructor. | Deposit `CONFIRMED`, withdrawal `PROCESSING`/`PAID`/`DISPUTE` return 500 instead of 400 with a meaningless message. A provider that retries on 5xx will retry forever. `PROCESSING` is a normal payout state ⇒ likely recurring 500s. |
| B5 | `InsideExPp.cpp:136, 143` | `InternalErrorException(code, msg, {})` — `{}` is a null JSON ⇒ same `insert` throw (`invalid_iterator.202`). | The intended message is replaced with a nlohmann error; still a 500. |
| B6 | `InsideExPp.cpp:557-561` | Withdrawal `EXPIRED` maps to `DepositLinkExpired` / `ExpireDepositLink`, which only saves a row (`BalanceController.cpp:273`). | Expired payout never refunds; the player's money stays in `pending_withdrawal` and the transaction type is a deposit type. |
| B7 | `InsideExPp.cpp:518-525`, `:545-550` | Idempotency only rejects when the latest row is *approved*. A duplicate `CANCELED` callback runs `withdrawalCancel` again. | **Double refund** (available += amount twice, pending -= amount twice, no pending ≥ amount check in `withdrawalCancel`). Also `CONFIRMED` after `CANCELED` decrements pending again. |
| B8 | `InsideExPp.cpp:297-333`, `:505-525` | No `SELECT ... FOR UPDATE` / unique constraint; check-then-write without lock. | Concurrent duplicate `PAID` callbacks can double-credit a deposit. |
| B9 | `InsideExPp.cpp:582, 655-656, 686-687`; `BalanceController.cpp:343-353, 1327-1338` | Approved payout decrements `pending_withdrawal` by `approval.amount + feeAmount`, but the player request reserved only `funds` (fee included in it, `WithdrawalAPI.cpp:743`), and `feeAmount` comes from the `WithdrawalRequestApprovedByPaymentProvider` row (non-zero, base currency). | Likely `logic_error "not enough money ... to withdraw"` ⇒ 500 on `CONFIRMED` when the player has no other pending withdrawals, or silently consumes another withdrawal's pending amount. Verify against production data before porting the accounting. |
| B10 | `InsideExPp.cpp:437, 576` | `(money_t)(double * 100)` truncates. | `"1224.29"` ⇒ 122428 cents (off by one) depending on binary representation. |
| B11 | `InsideExPp.cpp:888, 946` | `substr(0, 8126)` is applied to the JSON branch, the HTML branch keeps the whole body (comment says the opposite intent). | A valid JSON response longer than 8126 bytes fails to parse ⇒ treated as failure. HTML bodies are stored unbounded. |
| B12 | `InsideExPp.cpp:876-877, 934-935` | `set_validate_certificates(false)`. | MITM on payment API calls carrying the API key. |
| B13 | `DepositAPI.cpp:1566`, `WithdrawalAPI.cpp:1939` | Callback must be `{"data": "<string>"}`; if InsideEx sends `{"data": {...}, "signature": ...}` as an object, `get<std::string>()` throws ⇒ 500. | Either the provider really double-encodes, or every real callback fails. Confirm with provider docs/logs; the port must accept the real shape. |
| B14 | `InsideExPp.cpp:330-333`, `:449` | The NULL check on the link fee `a` only fires when the latest row IS the link row; for later callbacks a NULL `a` is converted to money without a check. | Undefined/zero fee depending on sqlpp null handling. |
| B15 | `InsideExPp.cpp:300-317` | Scalar subquery `(SELECT fee ... type = DepositLinkGenerated...)` without `LIMIT`. | Two link rows for one uuid ⇒ MySQL "Subquery returns more than 1 row" ⇒ 500. |
| B16 | `InsideExPp.cpp:205, 797` | Error text says "Fourbill" (copy-paste); `:964` withdrawal says "deposit". | Misleading logs / client messages. |
| B17 | `InsideExPp.cpp:630` | Withdrawal path throws `DepositErrorCode::DepositCurrencyConversionFailed`. | Wrong error code family. |
| B18 | `InsideExPp.cpp:633-694` | Approved and non-approved branches are identical. | Dead duplication. |
| B19 | `InsideExPp.cpp:222-225` | `catch (const BadRequestException& e) { throw e; }` — pointless copy-rethrow. | Noise. |
| B20 | `InsideExPp.cpp:972` | Signature compared with `==` (not constant-time). | Timing side channel (minor). |
| B21 | `InsideExPp.cpp:341`; `PaymentProviderBodies.h:15-19` | The same callback JSON stored as both request and response. | Storage duplication; no record of what we answered. |
| B22 | `InsideExPp.cpp:295, 501` | Found transaction's `payment_provider_id` / type family is never checked. | A validly signed callback with another provider's uuid (or a withdrawal uuid on the deposit route) would be processed. |
| B23 | `InsideExPp.cpp:440-451` | Deposit callbacks for non-PAID statuses still perform a live FX conversion; if the rate service is down, a `CANCELED` callback fails with 500 and writes a `DepositCurrencyConversionFailed` row. | Unnecessary dependency on FX for informational statuses. |
| B24 | `InsideExPp.cpp:931` | `pocket_address` uses the card number, `WithdrawalParameters::getCbuCvu()` is ignored. | If InsideEx expects CBU/CVU for ARS payouts, payouts go to the wrong field. Verify. |
| B25 | `InsideExTrxStatus.cpp:36-44` | `fromInt` casts negative values to the enum unchecked; `isFinal` unused and omits EXPIRED. | Dead code; don't port. |

---

## 9. Draft typed contract (for YAML specs)

Provider base URL: setting `insideex.base_url`. Auth: header `x-api-key: {insideex.api_key}`. All bodies `application/json`.

### Enums

```yaml
InsideExStatus:            # string, uppercase
  - PENDING
  - PROCESSING
  - PAID        # deposit success
  - EXPIRED
  - CANCELED
  - DISPUTE
  - CONFIRMED   # payout success
Currency: [ARS]            # only value used
```

### Operation: createDepositTransaction

```yaml
method: POST
path: /api/transaction/merchant/createTransaction   # from setting insideex.deposit_url
headers:
  x-api-key: string        # secret
request: CreateDepositRequest
  data: CreateDepositData
    amount: decimal-string   # "%.2f", major units
    callback_url: url
    currency: Currency
    customer_id: string      # player id as decimal string
    order_id: uuid-string    # our transaction uuid
    redirect_url: url
    fields: CreateDepositFields
      first_name: string (non-empty)
      last_name: string (non-empty)
      notation: string
responses:
  201: CreateDepositResponse
    pay_url: url            # required by us
    transaction_id: string  # optional, provider id
    # other fields unknown; stored verbatim
  other: error (body JSON or HTML; unknown schema)
```

### Operation: createPayout

```yaml
method: POST
path: /api/payout/merchant/create                   # from setting insideex.withdrawal_url
headers:
  x-api-key: string
request: CreatePayoutRequest
  amount: decimal-string     # "%.2f"
  callback_url: url
  currency: Currency
  customer_id: integer       # NOTE: number here, string in deposit
  order_id: uuid-string
  redirect_url: url
  ipn: string                # document id
  pocket_address: string     # card number (verify: maybe CBU/CVU)
  full_name: string
responses:
  201: CreatePayoutResponse
    payout_id: string
  other: error
```

### Callback: depositCallback (we serve) `POST /public/insideex/deposit_webhook`

```yaml
transport_body: { data: string }   # current code: JSON-in-string; verify real shape
payload: DepositCallback
  data: DepositCallbackData
    order_id: uuid-string          # our uuid (lookup key)
    transaction_id: string         # provider id
    status: InsideExStatus
    amount: decimal-string         # e.g. "321.0000000000"
    currency: string               # ISO code
    customer_id: string
    fee: decimal-string            # not used
    amount_init: decimal-string    # not used
    amount_uah: decimal-string     # not used
    amount_usdt: decimal-string    # not used
    fee_usdt: decimal-string       # not used
    course: decimal-string         # not used (provider rate)
    start_date: iso8601-string     # not used
    close_date: iso8601-string     # not used
  signature: hex64-lower           # sha256([data, api_key]) canonical form, see §3
  is_test: "true"                  # test builds only
responses: 200 (empty) | 400 | 500
```

### Callback: payoutCallback (we serve) `POST /public/insideex/withdrawal_webhook`

```yaml
transport_body: { data: string }
payload: PayoutCallback
  data: PayoutCallbackData
    order_id: uuid-string
    payout_id: string
    status: InsideExStatus
    amount: decimal-string          # ARS assumed
    # anything else is unknown; all of data is signed
  signature: hex64-lower
responses: 200 (body null) | 400 | 500
```
