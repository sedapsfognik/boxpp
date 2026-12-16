# Interkassa (InterkassaP2PPp) — source notes (old account_service)

Source of truth read for this note (paths relative to `services/account_service/api/` unless stated):

- `include/api/endpoints/deposit/InterkassaP2PPp.h` (72 lines), `src/api/endpoints/deposit/InterkassaP2PPp.cpp` (1694 lines)
- `tests/src/tests/InterkassaPpTests.cpp`
- Callers: `src/api/AccountAPI.cpp`, `src/api/endpoints/deposit/DepositAPI.cpp`, `src/api/endpoints/deposit/WithdrawalAPI.cpp`
- Helpers: `BasePp.cpp` (fee), `ExchangeCalculator.cpp`, `BalanceController.cpp`, `TransactionGuard.cpp`, `ApiException.cpp`, `utils/ResponseUtils.cpp`, `games/engine/src/engine/utils/Util.cpp` (`md5`), `games/engine/include/engine/game/utils/Util.h` (`encodeBase64`)
- Settings: `src/api/Settings.cpp:450-476`, `include/api/Settings.h:53-69`, `config/config.local.template:292-325`
- Swagger (the generated Interkassa client is built from it): `swagger.yaml:1564-1676` (outgoing withdraw API), `swagger.yaml:6069-6146` (deposit webhook), `swagger.yaml:14778-14830` (models)
- Generated client actually compiled (read for wire behaviour): `/Users/sedapsfognik/work/dlabs/account_api/build/generated/client/client/api/InterkassaApi.cpp`, `.../client/ApiClient.cpp` (build output, May 2026; generated from the swagger above)
- Migrations: `V1.080`, `V1.176`, `V1.191`, `V1.197`, `V1.202`, `V1.207`, `V1.211`, `V1.245`, `V1.247`, `V1.249`, `V1.250`, `V1.284`, `V1.313`

Note: `InterkassaP2PPp` derives from `IPaymentProvider` directly, NOT from `BasePp` (`InterkassaP2PPp.h:16`); it only calls the static `BasePp::calculateFee`.

---

## 1. Identity

| Item | Value | Source |
|---|---|---|
| Provider id | `5` (`engine::api::PaymentProvider::InterKassa`) | `engine/include/engine/api/PaymentProvider.h:16`; `InterkassaP2PPp.cpp:45-48` |
| DB name | `InterKassa` | `V1.080...sql:2`; `engine/src/PaymentProvider.cpp:30,60` |
| Provider currency (`payment_provider.currency`) | `6` = UAH | `V1.080...sql:2`; `V1.067...sql:3` |
| Deposit method | Card, Interkassa SCI "Nova" flow (`ik_payment_method=card`, `ik_payment_currency=UAH`), JSON interface (`ik_int=json`, `ik_act=process`); returns a payment-form URL | `InterkassaP2PPp.cpp:148-166` |
| Deposit currency | UAH only, hard-coded (`depositCurrency = UAH`, geo `"ua"`) | `:114`, `:141`, `:157`, `:163`, `:271` |
| Withdrawal method | Card payout via Interkassa API `/v1/withdraw`, `method=card` | `:511-527` |
| Withdrawal currency | the base real-money currency (`Settings::getBaseRealMoneyCurrency()`, USD in practice), purse looked up as `purseIds.at(USD)` | `:433`, `:515` |
| Deposit | Yes (redirect URL + deposit webhook) | `:61-220`, `:222-401` |
| Withdrawal | Yes (synchronous create + immediate status read); no withdrawal webhook (`processWithdrawalWebhook` returns `{}`) | `:408-608`, `:403-406` |
| PRM approve hooks | `approveWithdrawalByPrm`, `approveDepositByPrm` are stubs returning `{}` | `:50-58` |
| Polling | Background withdrawal status poller exists but is **never started** and its Interkassa branch is commented out | `:1158-1673`; `AccountAPI.cpp:471` (only `stop` is called) |
| Countries | `payment_provider_per_country (5, 233, archived)` — 233 = Ukraine | `V1.313...sql:41`; `V1.227...sql:207` |
| QA source type | `player_source_type (9, 'InterKassaQA')` | `V1.176...sql:11` |
| Current state | **Inactive and archived** since `V1.284` (`active = 0, archived_at = now() where name in ('InterKassa','Kvitum')`) | `V1.284...sql:5-7` |

### Migrations (chronological)

| Migration | Change |
|---|---|
| `V1.080__interkassa_payment_provider.sql` | insert `(5, 'InterKassa', currency 6, min_deposit 500, max_deposit 79000, default_deposit 5000, deposit_hints [5000,10000,25000,50000], min_withdrawal 500, max_withdrawal 39000, default_withdrawal 5000, withdrawal_hints [...], logo '')` |
| `V1.176__update_interkassa_settings.sql` | `min_deposit 700, max_deposit 78800, default_deposit 700, deposit_hints [700,1000,1500,2500,5000], min_withdrawal 2700, withdrawal_hints [2700,3500,5000,7500,10000], max_withdrawal 78800` (id 5); `player_source_type (9,'InterKassaQA')` |
| `V1.191__update_default_pp_hints_and_disable_interkassa.sql` | `default_deposit 700`, hints `[700,1000,1500,2000,2500,5000]`, **`active = false`** |
| `V1.197__enable_interkassa.sql` | `active = true` |
| `V1.202__increase_interkassa_min_deposit...sql` | `default_deposit 800, min_deposit 800, deposit_hints [800,1000,1500,2000,2500,5000]` |
| `V1.207__add_deposit_fee_and_new_deposit_promo_tables.sql:9-11` | adds column `deposit_fee_ratio`; InterKassa = **0.07** |
| `V1.211__create_hints_per_currency_per_payment_provider_table.sql:27` | limits move to `hints_per_currency_per_payment_provider`: `(currency 3 USD, provider 5, min_deposit 800, max_deposit 78800, default_deposit 800, [800,1000,1500,2000,2500,5000], min_withdrawal 2700, max_withdrawal 78800, default_withdrawal 500, [2700,3500,5000,7500,10000])`; old columns dropped from `payment_provider` |
| `V1.245...sql:25-35` | adds `withdrawal_steps`; provider 5 / USD = `[2700]`; drops `min_withdrawal` |
| `V1.247__add_interkassa_new_withdrawal_currencies..sql` | currency `(10,'BRL','R$')`; InterKassa **`withdrawal_fee_ratio = 0.02`** (unused by code, see §8); provider 5 / USD: `withdrawal_steps [2000], max_withdrawal 50000, default_withdrawal 2000, withdrawal_hints [2000,3000,4000,5000,10000,20000]` |
| `V1.249__add_insufficient_payment_provider_hints.sql:6` | hints row `(5, 6 /*UAH*/, min_deposit 30000, max_deposit 2999900, 0, '[0]', '[0]', 0, 0, '[0]')` — needed because the code requires UAH in the provider's currency set |
| `V1.250__update_withdrawal_payment_providers_hints.sql:1-3` | provider 5 / USD `withdrawal_hints [2000,3000,4000,5000,10000,20000]` |
| `V1.284__update_p2pay_deposit_hints.sql:5-7` | **`active = 0, archived_at = now()`** |
| `V1.313__add_payplace_payment_provider.sql:41` | `payment_provider_per_country (5, 233, now())` (archived) |

Runtime dependency on the hints table: `ExchangeCalculator::getPaymentProviderCurrencies` = set of `currency_id` rows for the provider (`ExchangeCalculator.cpp:201-213`); deposits require UAH in it (`InterkassaP2PPp.cpp:107-118`), withdrawals only require it non-empty (`:419-423`).

---

## 2. Outgoing calls to Interkassa

Four distinct calls. Three go through the swagger-generated cpprest client `io::swagger::client::api::InterkassaApi`; the deposit call uses `ApiClient::callApi` directly. One new `ApiConfiguration`/`ApiClient` per call. No explicit timeouts (cpprest default 30 s), no retries, all calls blocking (`.get()`).

### Generated-client wire behaviour (applies to all four)

From `ApiClient.cpp:74-178` and `InterkassaApi.cpp`:

- Final URL = `configuration.baseUrl` (cpprest `http_client` base URI) **+** the operation path (`/v1/withdraw`, `/v1/withdraw/{transaction_id}`), appended by cpprest.
- Swagger declares `consumes: multipart/form-data`, but `callApi` only builds multipart when there are *file* params; with plain form params and a non-JSON content type it sends **`application/x-www-form-urlencoded`** (`uri_builder::append_query`, percent-encoded) (`ApiClient.cpp:117-160`). GET calls have no body.
- Default headers from `ApiConfiguration` are added; `Accept: application/json`; cpprest `User-Agent` = configuration's (empty unless set).
- Response: status ≥ 400 ⇒ `ApiException(status, "error calling <op>: <reason>", body)`; `Content-Type` present and not containing `application/json` ⇒ `ApiException(500)`; else `web::json` parse and `Model::fromJson` (missing fields keep defaults: strings empty, `code` 0) (`InterkassaApi.cpp:105-150`).

### 2.1 Create deposit payment form ("process" request)

`InterkassaP2PPp::requestDeposit` (`:61-220`) builds the form, `requestRedirectUrl` (`:610-664`) sends it.

- Method/URL: `POST {payments.inter_kassa.deposit_api_address}` — the base URL itself is passed as the path to `callApi` (`:621-623`), so the request goes to the base URL (template `https://sci.interkassa.com`, i.e. root path `/`).
- Headers: none beyond the defaults (no auth header — SCI is authenticated by `ik_sign`). Body: `application/x-www-form-urlencoded` (see above; the code passes `"multipart/form-data"` but no file params, `:629`).
- TLS certificate validation **disabled** (`:614`).
- Form fields (`:150-166`), all strings:

| Field | Value | Notes |
|---|---|---|
| `ik_act` | `process` | asks SCI to process and return the payment form instead of rendering a page |
| `ik_desc` | `Settings::getInterkassaDepositDescription()` | template "Deposit to PokerCasta" |
| `ik_int` | `json` | JSON interface |
| `ik_co_id` | checkout id of the checkout whose `geos` contains `"ua"` | `getCheckout("ua")` (`:141-146`, `:1675-1693`); missing ⇒ 500 "no such 'ua' geo found in Interkassa settings" |
| `ik_pm_no` | our transaction uuid | lookup key in the webhook |
| `ik_am` | `std::to_string(ceil(convertedUAH/100.0 + fee/100.0))` | **integer UAH, rounded up**, no decimals (e.g. `"421"`) (`:127-128, 156`) |
| `ik_cur` | `UAH` | `CurrencyTools::toString(UAH)` |
| `ik_sub_acc_no` | `std::to_string(playerId)` | |
| `ik_customer_first_name` | `player.first_name` from DB | `:130-138, 159` |
| `ik_customer_last_name` | `player.second_name` from DB | `:160` |
| `ik_customer_phone` | `phone.name` of the player's active (non-archived) phone link, via LEFT JOIN `phone_per_player_link` ⇒ `phone` | may be NULL/empty (`:133-138, 161`) |
| `ik_payment_method` | `card` | |
| `ik_payment_currency` | `UAH` | literal |
| `ik_ia_u` | `Settings::getInterkassaDepositWebhookUrl()` | interaction (callback) URL; template `$API_PUBLIC_HOST/public/interkassa/deposit_webhook` |
| `ik_result_url` | `Settings::getInterkassaResultUrl() + uuid` | template `$WEBSITE_ADDRESS/depositresult?order_id=` |
| `ik_sign` | signature, below | computed before the `ik_sign` key exists (C++17 sequencing of `a = b`, `:166`) |

**Request signature** — `createInterkassaSignature(map, secretKey)` (`:1096-1111`):

1. Iterate the `std::map<string,string>` ⇒ keys in **ascending byte order**.
2. Keep only keys whose first 3 chars are `ik_` (`:1102`).
3. Concatenate each **value** followed by `:` (keys are not included).
4. Append the secret key (`payments.inter_kassa.secret_key`) with no trailing colon.
5. `md5` → raw 16 bytes (`Util.cpp:99-107`) → standard Base64 with `=` padding (`Util.h:400-405`, 24 chars).

For the deposit form the signed order is:
`ik_act, ik_am, ik_co_id, ik_cur, ik_customer_first_name, ik_customer_last_name, ik_customer_phone, ik_desc, ik_ia_u, ik_int, ik_payment_currency, ik_payment_method, ik_pm_no, ik_result_url, ik_sub_acc_no` then the secret.

```
ik_sign = base64(md5_raw( join(values_sorted_by_key, ":") + ":" + secret_key ))
```

- Response handling (`:618-663`):
  - non-200 ⇒ `ApiException` ⇒ caught ⇒ `InternalErrorException(DepositPreparationFailed, "Interkassa deposit preparation error: ...")`.
  - body parsed as JSON; `resultMsg` (string, default "") must equal `"Success"` and `resultCode` (int, default -1) must equal `0`, else `InternalErrorException(DepositPreparationFailed, "Failed to generate payment redirect URL. Code: %1%. Message: %2%")`.
  - redirect URL = `resultData.paymentForm.action` (string). `paymentForm.method` and `paymentForm.parameters` are **ignored**.
  - Returns `(action URL, full response JSON)`; the response JSON is stored on the link row.

Expected success response shape (fields the code touches):

```json
{ "resultCode": 0, "resultMsg": "Success",
  "resultData": { "paymentForm": { "action": "https://..." } } }
```

### 2.2 Create withdrawal (payout)

`InterkassaP2PPp::requestWithdrawal` (`:408-608`) → `InterkassaApi::requestInterkassaWithdrawal`.

- Method/URL: `POST {payments.inter_kassa.withdrawal_api_address}/v1/withdraw` (base from setting `:491`, path from swagger `swagger.yaml:1564`, `InterkassaApi.cpp:276`). With the template value `https://api.interkassa.com/v1/withdraw` this becomes `.../v1/withdraw/v1/withdraw` — see §8.
- Headers (`:492-496`):
  - `Authorization: <payments.inter_kassa.api_key>` — the raw setting value, no scheme added (so the setting must already hold e.g. `Basic <base64>`; the `user_id` config key is not read anywhere).
  - `Ik-Api-Account-Id: <checkout id>` — the checkout selected by the player's traffic country (lower-cased) (`:482-488`).
  - `Accept: application/json`; body `application/x-www-form-urlencoded`.
- TLS validation: default (on).
- Form fields (`:511-527`, generated client `InterkassaApi.cpp:314-356` always sends all 15):

| Field | Value |
|---|---|
| `amount` | `std::to_string(convertedFunds.cents / 100)` — **integer division: whole units, cents dropped**; currency is the base currency so `convertedFunds == funds` |
| `currency` | base currency code (e.g. `USD`) |
| `action` | `process` |
| `paymentNo` | withdrawal uuid (`transactionInfo.second` = uuid of the approval row = lifecycle uuid) |
| `purseId` | `checkout.purseIds.at(USD)` (throws `std::out_of_range` if the checkout has no USD purse) |
| `details[card]` | `withdrawalParameters.getCardNumber()` with all spaces removed |
| `details[phone]` | `withdrawalParameters.getPhoneNumber().substr(3)` — "without country code and '+' sign"; assumes a 3-char prefix like `+55` |
| `details[first_name]` | card holder name up to the first space |
| `details[last_name]` | card holder name after the first space (rest of string) |
| `details[document_id]` | `""` (commented out, PIX/Brazil) |
| `details[pix_key]` | `""` |
| `details[email]` | `""` |
| `method` | `card` |
| `useShortAlias` | `true` |
| `calcKey` | `psPayeeAmount` (amount is what the payee receives) |

Validation before the call: card holder name must contain a space, else `BadRequestException(0, "incorrect card holder name provided - both first and last name required")` (`:500-504`); player traffic country required (`:425-431`); checkout for that geo required (`:482-488`).

- Response model `InterkassaRequestWithdrawalResponse` (`swagger.yaml:14778-14786`): `status: string`, `code: integer`, `message: string`. Success iff `status == "ok"` (`:573`).
- Exceptions from the POST are caught and only appended to a text (`additionalWithdrawalInfo`, `:553-561`).
- Then **always** calls 2.3 (`:563`), see the decision table in §5.

### 2.3 Get withdrawal by paymentNo

`getInterkassaWithdrawalTransactionByPaymentNo(uuid, headers)` (`:707-734`) → `InterkassaApi::getInterkassaWithdrawalTransactionByPaymentNo`.

- `GET {withdrawal_api_address}/v1/withdraw?paymentNo=<uuid>`; same `Authorization` and `Ik-Api-Account-Id` headers as the caller passes.
- Response `InterkassaWithdrawalInfoByPaymentNo`: `status: string`, `code: integer`, `data: array<InterkassaWithdrawalDetails>` (`swagger.yaml:14796-14806`).
- Any exception ⇒ logged, returns `nullptr` (`:724-733`).
- The whole response (`toJson().serialize()`) becomes the stored `payment_provider_response` and the "withdrawal_info" returned to the PRM (`:571, 596, 607`).

### 2.4 Get withdrawal by Interkassa id (poller only, dead)

`getInterkassaWithdrawalTransactionById(id)` (`:666-705`) → `GET {withdrawal_api_address}/v1/withdraw/{transaction_id}` (path param integer). Headers: `Authorization`, `Ik-Api-Account-Id` of the checkout for **hard-coded geo `"br"`** (`:670-682`). Response `InterkassaWithdrawalInfo`: `status: string`, `code: integer`, `data: InterkassaWithdrawalDetails`. Exceptions ⇒ `nullptr`.

`InterkassaWithdrawalDetails` (`swagger.yaml:14807-14830`), all strings: `id, psTrnId, purseId, accountId, coId, paymentNo, paywayId, state, result, created, processed, payerWriteoff, payeeReceive, ikFee, ikPrice` (`chargebacked` commented out). None of these fields are read by live code; the commented poller reads `data[0].id` (`:1223-1225`).

---

## 3. Incoming callbacks

### 3.1 Deposit webhook — `POST /public/interkassa/deposit_webhook`

Route `AccountAPI.cpp:1143` with `ZeroValidator` (no JSON parsing) → `AccountAPI::processInterkassaDepositWebhook` (`DepositAPI.cpp:1243-1300`) → `InterkassaP2PPp::processDepositWebhook` (`InterkassaP2PPp.cpp:222-401`).

Body parsing (`DepositAPI.cpp:1251`): `web::http::uri::split_query(web::http::uri::decode(request.body()))`:
1. the **whole** urlencoded body is percent-decoded first (`%XX` only; `+` is NOT turned into a space),
2. then split on `&` (cpprest also falls back to `;`) and on the first `=` of each pair,
3. into a `std::map<string,string>` ⇒ `json_t` object ⇒ passed as `ordered_json_t`.
Swagger declares `multipart/form-data` (`swagger.yaml:6075-6076`) but only urlencoded bodies parse correctly.

Payload fields (swagger `swagger.yaml:6078-6136`): `ik_pm_no, ik_sign, ik_co_id, ik_co_prs_id, ik_desc, ik_inv_id, ik_inv_crt, ik_inv_prc, ik_inv_st, ik_trn_id, ik_co_rfn, ik_am, ik_cur`, plus `is_test` (tests only). Read by the code: `ik_sign`, `ik_pm_no`, `ik_co_id`, `ik_trn_id`, `ik_cur`, `ik_am`, `ik_inv_st`. All others only participate in the signature.

**Signature verification** — `checkInterKassaSignature(map, secret)` (`:1113-1154`):

1. For keys in `{ik_desc, ik_inv_crt, ik_inv_prc, ik_customer_address, ik_customer_city, ik_customer_country, ik_customer_first_name, ik_customer_last_name}` replace every `+` with a space (works around step 1 above not decoding `+`) (`:1117-1134`).
2. Iterate the map (keys ascending), skip `ik_sign` and `is_test`, append `value + ":"` for **every other key, including non-`ik_` keys** (`:1137-1145`).
3. Append the secret (`payments.inter_kassa.secret_key`; `"DummySecretKey"` in test builds when `is_test == "true"`) (`:230-237`, `:1148`).
4. `base64(md5_raw(...))` (`:1150`).
5. Compare with `uri::decode(map.at("ik_sign"))` (decoded a second time; `.at` throws if missing) (`:1151-1153`).
6. Mismatch ⇒ 400, code `FailedSignatureCheck = 1`, "failed signature check" (`:237-240`).

Processing after the signature:

1. `ik_pm_no` ⇒ our uuid; latest `transaction` row by uuid (`ORDER BY id DESC LIMIT 1`) (`:242-258`). None ⇒ 400 code `FailedToFindTransactionId = 2` (`:260-263`). Latest type `DepositWebhookApprovedByPaymentProvider` ⇒ 400 code 0 "transaction is already finished" (`:265-268`).
2. Checkout check: `ik_co_id` must equal the `"ua"` checkout id (`"DummyCheckoutId"` in test mode), else 400 code `FailedCheckoutCheck = 3` (`:271-282`).
3. `transactionId = ik_trn_id` (external id), `currency = fromString(ik_cur)`, `amount = (money_t)(lexical_cast<double>(ik_am) * 100)` (truncation) (`:284-288`).
4. Convert to base currency (`fromPaymentCurToBaseCur`); failure ⇒ row `DepositCurrencyConversionFailed` (no balance effect) + 500 (`:293-334`).
5. `delta = base(ik_am) - latestRow.fee` (`:336-337`) — the fee of the *latest* row (the link row, or a later declined row that copied it).
6. Status: `ik_inv_st == "success"` ⇒ approve, **anything else ⇒ decline** (`:339-370`).

| `ik_inv_st` | Our transaction type | UpdateBalanceReason | Balance effect | Handler / HTTP |
|---|---|---|---|---|
| `success` | `DepositWebhookApprovedByPaymentProvider` | `DepositApproveByPp` | **credit** `delta` to available; deposit bonus update; deposit-limit usage increment (`BalanceController.cpp:328-331, 1031-1060`) | `notifyBalanceUpdated(DepositApproveByPp, delta)` + `notifyBonusesUpdated`; 200 empty |
| anything else (`new`, `waitAccept`, `process`, `canceled`, `fail`, empty, ...) | `DepositWebhookDeclinedByPaymentProvider` | `DepositDeclineByPp` | none (row only) | `notifyBalanceUpdated(DepositDeclineByPp)`; 200 empty |

Row fields for both: `fee = latestRow.fee`, provider = InterKassa, uuid = latest row's uuid, external id = `ik_trn_id`, request = none, response = the webhook body `dump()` (`:345-364`, `:375-394`). Return `{transaction_type, player_id, transaction_uuid[, delta]}`.

Responses we return (`DepositAPI.cpp:1256-1299`): success 200 empty body (`Content-Type: application/json`); `BadRequestException` ⇒ 400 with a JSON string body (`fireBadRequest(..., exception.what())`); other ⇒ 500 `{"error":{"code":0,"description":"internal error"}}`. An unexpected `transaction_type` would be a 400.

Idempotency: only "latest row is approved" (test `InterkassaPpTests.cpp:88-94` expects the duplicate to fail and the balance to stay). No row lock; a non-success callback after success is rejected; a success after a non-success is credited.

### 3.2 Withdrawal webhook

None. `processWithdrawalWebhook` returns `{}` (`:403-406`) and no route is registered. Withdrawal outcome is decided synchronously at creation (§5) or by the (dead) poller (§4).

---

## 4. Polling / status checks

`startCheckingWithdrawalStatuses()` (`:1324-1658`) / `stopCheckingWithdrawalStatuses()` (`:1660-1673`). **`start` is never called anywhere** (grep: only the declaration and `AccountAPI.cpp:471` calling `stop`, which returns immediately because `m_CheckWithdrawalActive` is false). Even if started, both Interkassa `case` branches that would enqueue Interkassa transactions are commented out (`:1213-1233`, `:1280-1301`), so only `PaymentProvider::Test` rows would be processed. Documented for completeness:

- Task 1 (`m_CheckWithdrawalTask`, every `withdrawal_refresh_thread.notify_frequency_ms`, `:1431-1532`):
  - Query (`getPendingWithdrawalTransactionsInfo`, `:1246-1322`): `SELECT max(id) FROM transaction GROUP BY uuid HAVING max(type_id) = WithdrawalRequestApprovedByPaymentProvider LIMIT transactions_count`, joined back to the row.
  - Interkassa item: `GET /v1/withdraw/{id}`; if `status == "ok"`: `code == 0` ⇒ `approveWithdrawalRequestByPp`; `code == 43101` ⇒ still pending; any other code ⇒ `declineWithdrawalRequestByPp(..., WithdrawalRequestDeclinedByPaymentProvider, "Withdrawal transaction request got declined by InterKassa")` (`:1449-1483`).
  - Test provider item: even transaction id ⇒ approve, odd ⇒ pending (`:1485-1497`).
- Task 2 (`m_CheckPreparationWithdrawalsTask`, every `old_withdrawals_notify_frequency_ms`, `:1535-1655`):
  - Query (`getPendingWithdrawalTransactionsInfoForAllowedDaysNumber`, `:1158-1244`): rows with `created_at` between `date(now - withdrawal_allowed_milliseconds_number_to_confirm_transaction) 00:00:00` and `today 23:59:59`, grouped by uuid, `HAVING max(type_id)` in {`WithdrawalRequestApprovedByPaymentProvider`, `WithdrawalRequestedByPlayer`, `WithdrawalWebhookQueuedByPaymentProvider`}.
  - Each item ⇒ `declineWithdrawalRequestByPp(..., WithdrawalRequestApprovalPeriodExpired, "...did not approve withdrawal transaction for allowed number of days")`.
- `approveWithdrawalRequestByPp` (`:806-975`): new pooled connection, GET by paymentNo (geo `"br"` checkout), require `status == "ok"`; upsert `player_payment_method(player, provider 5, data = response JSON)`; convert funds to base; row `WithdrawalWebhookApprovedByPaymentProvider` reason `WithdrawalApproveByPp` (`pending -= delta`), parent id = `transactionInfo.first`; `notifyBalanceUpdated`. No `TransactionGuard` (autocommit per statement).
- `declineWithdrawalRequestByPp` (`:977-1094`): same lookup and upsert; row `<transactionType>` reason `WithdrawalRequestDeclineByPp` ⇒ Interkassa special refund (below); notify.

If the billing service ever needs Interkassa payout status polling, re-derive it from the provider docs; this code is not a reliable reference (§8 B13-B16).

---

## 5. Balance / DB effects per step

Rows go to `transaction` via `BalanceController::updateBalance` → `saveTransaction`; balance changes via `BalanceStorageMysqlImpl::updateBalance(amount, inPlay, reserved, pendingWithdrawal)` + audit.

### Deposit request (`DepositAPI.cpp:303-575` → `InterkassaP2PPp.cpp:61-220`)

0. `requestDepositImpl` writes `DepositRequestedByPlayer` (no balance effect, new uuid), commits, then calls `InterkassaP2PPp{db}.requestDeposit(...)` (`DepositAPI.cpp:398-401`).
1. Require UAH in hints currencies (`:107-118`) — else `InternalErrorException(FundsInvalidCurrency, ..., {})` (see §8 B6).
2. `convertedFunds = base → UAH` (`ExchangeCalculator::fromBaseCurToPaymentCur`; for UAH↔base it uses the fixed `payments.general.fixed_rates.uah_to_usd_rate` when configured, else the live rate; result `lrint`-rounded, `ExchangeCalculator.cpp:137-181`). ServiceError ⇒ returns error JSON from `depositCurrencyConversionFail` (row `DepositCurrencyConversionFailed`, reason `DepositCurrencyConversionFail`, no balance effect, request = client body, response = error text) (`:120-125`, lambda `:72-105`); caller maps code `DepositCurrencyConversionFailed` to 500 (`DepositAPI.cpp:201-213`).
3. `feeFunds = calculateFee(db, convertedUAH, deposit)` = `ceil(x/(1-0.07) - x)` UAH cents (`BasePp.cpp:61-66`); `ik_am = ceil((x + fee)/100)` whole UAH (`:127-128`).
4. Load player names/phone, pick `"ua"` checkout, build and sign the form (`:130-166`).
5. Call SCI (`:176`) — unless test mode. ServiceError throws `InternalErrorException` out of `requestDeposit` ⇒ `requestDepositImpl` catch ⇒ row `DepositLinkGenerationByPaymentProviderFailed` (reason `DepositLinkGenerationByPpFail`, request = client body, response = exception text) and 500 `DepositPreparationFailed` (`DepositAPI.cpp:527-551`). Our signed form and the provider response are NOT stored on failure.
6. After the link exists: `baseCurrFunds = UAH → base` (round trip of the converted amount) and `baseCurrFeeFunds = fee UAH → base`; failure ⇒ conversion-failed row + error (a link was already created at Interkassa) (`:179-192`).
7. Row `DepositLinkGeneratedByPaymentProvider`, fee = base fee cents, reason `DepositLinkGenerationByPp` (no balance effect), delta = round-tripped base funds, request = form map as JSON object, response = SCI response JSON; no external id (`:194-217`).
8. Client response `{"url": action, "transaction_uuid": uuid}`; caller notifies `DepositLinkGenerationByPp` (`DepositAPI.cpp:217-233`).

### Deposit webhook — §3.1 table. Only `success` credits (`delta = base(ik_am) - fee`).

### Withdrawal

0. Player request reserves `funds`: `available -= funds`, `pending += funds` (`WithdrawalAPI.cpp:774-795`, `BalanceController::withdrawalRequestByPlayer`).
1. PRM approval (`approveWithdrawalByPrmV2`, `WithdrawalAPI.cpp:1688-1804`) or risk-manager approval (`reviewWithdrawalByRiskManager`, `:827-965`) — inside an open `TransactionGuard` with the latest row locked `FOR UPDATE` — writes `WithdrawalApprovedByPrm|...ByRiskManager` (no balance effect) and calls `finalizeWithdrawalApproval` → `InterkassaP2PPp{db}.requestWithdrawal(...)` (`:1250-1290`). The HTTP calls run while the DB transaction and row lock are held.
   - Legacy `approveWithdrawalByPrm` (V1, `:1038-1216`) also dispatches Interkassa (`:1128-1164`) but passes empty card/holder/phone, so it always fails at the holder-name check.
2. `requestWithdrawal` decision table (`:563-607`):

| POST result | GET-by-paymentNo result | Outcome |
|---|---|---|
| any | `nullptr` or `status != "ok"` | `instantDeclineWithdrawalRequestByPaymentProvider`; response text = `POST.toJson() + "\n" + exception text` (null-deref if the POST threw, §8 B1) |
| `status != "ok"` | `status == "ok"` | `instantDecline...`; text = POST JSON + `"\nwithdrawal request status is not \"ok\": \n"` + POST JSON |
| `status == "ok"` | `status == "ok"` | row `WithdrawalRequestApprovedByPaymentProvider`, reason `WithdrawalRequestApproveByPp` (row only, money stays in pending), request = form params JSON, response = GET JSON, `fee` empty, no external id; returns `{"withdrawal_info": "<GET JSON string>"}` |

   - `instantDecline...` (`:736-804`): upserts `player_payment_method(player_id, payment_provider_id 5, data = <response text>)` (dedupe by exact `data`), then row `WithdrawalRequestDeclinedByPaymentProvider`, reason `WithdrawalRequestDeclineByPp`, parent transaction id = approval row id, request = params JSON, response = text. Balance: InterKassa-specific `withdrawalRequestDeclineByInterKassaPaymentProvider`: `available += funds`, `pending -= funds` (no fee/tax part) (`BalanceController.cpp:355-360, 1381-1420`). Returns `{"error":{"code": <UpdateBalanceReason int of WithdrawalRequestDeclineByPp>, "description": "interkassa responded: ..."}}`.
   - `requestWithdrawal` itself never opens a `TransactionGuard`; `withdrawalCurrencyConversionFail` opens one but never commits (`:435-466`).
3. Caller (`WithdrawalAPI.cpp:1268-1287`): if the result has `"error"` (object or `[0]` of an array) ⇒ 500 detailed, **no commit ⇒ the decline row, the refund, the payment-method insert and the approval row are all rolled back** (withdrawal returns to its pre-approval state). Else commit, `notifyBalanceUpdated(WithdrawalApproveByPp)`, 200 with `{"withdrawal_info": ...}`.
4. Final payout status: no webhook, poller dead (§4) ⇒ a successful Interkassa withdrawal stays at `WithdrawalRequestApprovedByPaymentProvider` with the money in `pending_withdrawal` forever unless handled manually.

---

## 6. Settings

`Settings.cpp:450-476`, keys under `payments.inter_kassa` (`config.local.template:292-325`). Never copy secret values.

| Key | Getter | Used? | Meaning | Template |
|---|---|---|---|---|
| `user_id` | — (not parsed) | no | Interkassa API user id | env `INTERKASSA_USER_ID` |
| `api_key` | `getInterkassaApiKey()` | yes | **Secret.** Sent verbatim as the `Authorization` header to the withdraw API | env `INTERKASSA_API_KEY` |
| `secret_key` | `getInterkassaSecretKey()` | yes | **Secret.** SCI signing key (deposit form and webhook) | env `INTERKASSA_SECRET_KEY` |
| `test_key` | `getInterkassaTestKey()` | no | **Secret.** SCI test key | env `INTERKASSA_TEST_KEY` |
| `deposit_api_address` | `getInterkassaDepositApiAddress()` | yes | SCI URL | `https://sci.interkassa.com` |
| `deposit_description` | `getInterkassaDepositDescription()` | yes | `ik_desc` | `Deposit to PokerCasta` |
| `result_url` | `getInterkassaResultUrl()` | yes | `ik_result_url` prefix (+uuid) | `$WEBSITE_ADDRESS/depositresult?order_id=` |
| `postpone_url` | `getInterkassaPostponeUrl()` | no | pending page | `$WEBSITE_ADDRESS/depositpostponed` |
| `deposit_webhook_url` | `getInterkassaDepositWebhookUrl()` | yes | `ik_ia_u` | `$API_PUBLIC_HOST/public/interkassa/deposit_webhook` |
| `withdrawal_api_address` | `getInterkassaWithdrawalApiAddress()` | yes | base URL for `/v1/withdraw` calls | `https://api.interkassa.com/v1/withdraw` (§8 B4) |
| `checkouts[]` | `getInterkassaCheckouts()` | yes | `{geos: [lowercase ISO-2], id: <checkout id>, purse_ids: [{currency, id}]}`; template: `ua` ⇒ checkout `INTERKASSA_UA_CHECKOUT_ID` with UAH purse `INTERKASSA_UAH_PURSE_ID`; `kz`,`br` ⇒ `INTERKASSA_KZ_BR_CHECKOUT_ID` with USD purse `INTERKASSA_USD_PURSE_ID` | |
| `withdrawal_refresh_thread.transactions_count` | `getInterkassaWithdrawalsRefreshThreadsCount()` | poller only | batch LIMIT | `100` |
| `withdrawal_refresh_thread.notify_frequency_ms` | `getInterkassaWithdrawalsRefreshFrequency()` | poller only | task 1 period | env |
| `withdrawal_refresh_thread.old_withdrawals_notify_frequency_ms` | `getInterkassaOldWithdrawalsRefreshFrequency()` | poller only | task 2 period | env |
| `withdrawal_allowed_milliseconds_number_to_confirm_transaction` | `getInterkassaWithdrawalAllowedMillisecondsNumberToApproveTransaction()` | poller only | approval window | env |

`InterkassaCheckout` is held in a `std::set` ordered by checkout `id` (`Settings.cpp:139-142`); `getCheckout(geo)` returns the first (lowest id) checkout whose `geos` contains `geo` (`InterkassaP2PPp.cpp:1675-1693`).

Indirect: `payments.general.real_money_currency`, `payments.general.fixed_rates.uah_to_usd_rate` (fixed UAH/USD rate override, `ExchangeCalculator.cpp:153-166`), `payments.general.cache_ttl_in_seconds`. DB: `payment_provider.{deposit_fee_ratio 0.07, withdrawal_fee_ratio 0.02, active, archived_at}`, hints rows, `payment_provider_per_country`.

---

## 7. Nuances (easy to lose in a port)

1. **Two Interkassa products, two auth schemes**: SCI (deposits) is signed with `ik_sign` (MD5 + secret, base64); the REST withdraw API uses an `Authorization` header (raw setting value) plus `Ik-Api-Account-Id`.
2. **Signature = values only**, sorted by key byte-order, joined with `:`, secret appended after a final `:`, MD5 **raw bytes** then Base64 (not hex).
3. Outgoing signing keeps only `ik_*` keys; webhook verification uses **all** keys except `ik_sign` and `is_test`.
4. Webhook body is percent-decoded as a whole before splitting, and `+` is converted to space only for 8 named fields — a faithful port should parse urlencoded properly (`+` ⇒ space, per-value decoding) and then verify; check the result matches what Interkassa signs.
5. `ik_sign` in the webhook is URI-decoded twice.
6. `ik_am` sent is an **integer string, rounded up** (`ceil`) in UAH; the webhook `ik_am` is parsed as a double and truncated to cents.
7. The credited amount is whatever Interkassa reports in `ik_am`/`ik_cur`, converted at callback-time rates, minus the stored fee; the ceil overshoot (≤ 1 UAH) is credited to the player.
8. Deposit success is exactly `ik_inv_st == "success"`; every other state is recorded as a **decline** and the player is notified of a decline, yet a later `success` still credits.
9. The webhook also verifies `ik_co_id` equals the UA checkout id.
10. Deposit geo is hard-coded `"ua"`; withdrawal geo is the player's traffic country; the poller hard-codes `"br"`.
11. Deposit only uses `resultData.paymentForm.action`; it ignores `paymentForm.method`/`parameters`.
12. Withdrawal amount: base currency, whole units (cents truncated), `calcKey=psPayeeAmount` (payee gets exactly `amount`), no fee applied by us.
13. Withdrawal phone: first 3 characters stripped. Card number: spaces stripped. Holder name split on the first space.
14. Withdrawal outcome is decided by a GET-by-paymentNo immediately after the POST; the stored provider response is the GET response, not the POST response.
15. The generated client sends `application/x-www-form-urlencoded` although the spec says multipart; empty `details[document_id]`, `details[pix_key]`, `details[email]` are always sent.
16. Interkassa decline has its own refund path in `BalanceController` (refunds `delta` only, `BalanceController.cpp:357-359`).
17. Decline responses reuse `UpdateBalanceReason::WithdrawalRequestDeclineByPp`'s integer as an error "code".
18. Test mode (`is_test`, `__ALLOW_BOTS__` builds only): deposit returns `DummyRedirectUrl` without calling SCI; webhook verified with `DummySecretKey` and checkout `DummyCheckoutId`. The test computes `ik_am` as `%.2f` of `(amount+fee)*rate/100` (`InterkassaPpTests.cpp:61`).
19. Error codes local to this provider: `FailedSignatureCheck = 1`, `FailedToFindTransactionId = 2`, `FailedCheckoutCheck = 3` (`:34-39`); GumBallPay reuses code 2 deliberately (`GumBallPayPp.cpp:577`).
20. SCI TLS validation is disabled; withdraw API TLS validation is on.

---

## 8. Bugs and smells

| # | Where | What is wrong | Impact |
|---|---|---|---|
| B1 | `InterkassaP2PPp.cpp:565-568` | If the POST threw, `requestInterkassaWithdrawalResponse` is `nullptr`; when the GET also fails, `requestInterkassaWithdrawalResponse->toJson()` dereferences null. | Process crash (segfault) on a network failure during withdrawal approval. |
| B2 | `:573-583` | POST `status != "ok"` but GET-by-paymentNo `"ok"` ⇒ we decline and refund. "ok" on the GET may mean a payout with that paymentNo exists. | Possible **double payout** (provider pays, we refund). Also the decline text concatenates the POST JSON twice. |
| B3 | `:507` | `getPhoneNumber().substr(3)` assumes a 3-char `+CC` prefix; throws `std::out_of_range` for shorter strings; strips a digit for `+7` (KZ). | Wrong phone for KZ; 500 for short/empty phones. |
| B4 | `config.local.template` `withdrawal_api_address` + `swagger.yaml:1564` | Base URL already ends in `/v1/withdraw` and the generated client appends `/v1/withdraw` again. | With the template value every withdraw call hits `/v1/withdraw/v1/withdraw`. Check the production value before porting. |
| B5 | `:515`, config `checkouts` | `purseIds.at(USD)`: the UA checkout has only a UAH purse. | UA players' withdrawals throw `std::out_of_range` ⇒ 500, rollback. Only KZ/BR players can withdraw. |
| B6 | `:110, 117, 422` | `InternalErrorException(code, msg, {})` — null JSON passed to the 3-arg ctor, whose `insert(begin,end)` throws `invalid_iterator.202` (`ApiException.cpp:36-40`). | Message lost; still a 500. |
| B7 | `:511` | `amount = cents / 100` integer division. | Cents of every withdrawal silently dropped (payee gets less than approved; the pending reserve is released only via manual handling). |
| B8 | `:408-608`; `V1.247:3` | `withdrawal_fee_ratio = 0.02` in DB, but `requestWithdrawal` never calls `calculateFee`. | Configured withdrawal fee is ignored. |
| B9 | `:339-370` | Any `ik_inv_st` other than `success` is a decline. Interkassa sends intermediate states (e.g. `process`, `waitAccept`). | Players are notified "declined" for in-progress payments; transaction history shows a decline before the approval. |
| B10 | `:245-268` | Idempotency = "latest row is approved"; no row lock / unique constraint. | Concurrent duplicate `success` callbacks can double-credit. |
| B11 | `:287` | `(money_t)(double * 100)` truncation. | Off-by-one-cent credits. |
| B12 | `:1117-1134, 1137-1145`; `DepositAPI.cpp:1251` | Whole-body decode then split; `+`→space only for 8 fields; all keys (not only `ik_*`) signed. | Values containing `%26`, `%3D`, a literal `+` in those fields, or spaces in other fields, or any extra non-`ik_` field, break the signature ⇒ 400. |
| B13 | `AccountAPI.cpp:471`; no `startCheckingWithdrawalStatuses()` call | Poller never started; Interkassa branches commented out (`:1213-1233`, `:1280-1301`). | No final status for Interkassa payouts; pending withdrawals never settle automatically. |
| B14 | `:1453` | Poller dereferences `getTransactionByIdResponse` without a null check. | Crash if revived. |
| B15 | `:1164-1180` | "Too old" task selects rows created **within** the last N days (`created_at >= now-N` day start .. today), the opposite of "older than N". `max(type_id)` per uuid used as "current state" assumes type ids are monotonic in the lifecycle. | Would decline fresh withdrawals if revived; state detection unreliable. |
| B16 | `:1457-1481` | Poller decides on the envelope `code` (0 / 43101) rather than the payout `data.state`/`result`. | Semantics unverified against Interkassa docs. |
| B17 | `:179-192` | Base-currency conversions run **after** the SCI link is created. | On FX failure the player has a live Interkassa payment form while we answer 500 and record a failure; a later webhook still credits. |
| B18 | `DepositAPI.cpp:527-551` | On SCI failure only the client body and exception text are stored; our signed form and the provider's response are lost. | Poor diagnosability. |
| B19 | `:133-161` | `playerRow.front()` without emptiness check; multiple active phone links ⇒ arbitrary row; NULL names/phone sent as empty strings. | UB if the player row is missing; nondeterministic phone. |
| B20 | `:435-466` | `withdrawalCurrencyConversionFail` opens a `TransactionGuard` but never commits; returns a deposit error code. | Relies on the caller's guard; wrong error family. |
| B21 | `:742-774`, `:834-865`, `:1010-1041` | `savePaymentMethod` copy-pasted three times; stores a raw provider response/error text as a "payment method" `data`, dedup by exact string. | A new junk `player_payment_method` row per attempt (except when rolled back). |
| B22 | `:801-803` | Error `code` is an `UpdateBalanceReason` integer. | Clients can't interpret the code. |
| B23 | `WithdrawalAPI.cpp:1128-1164` | Legacy V1 PRM approval builds `WithdrawalParameters` without card/holder/phone. | Always fails with "incorrect card holder name" for Interkassa. |
| B24 | `:1151` | `depositWebhookMap.at("ik_sign")` throws `std::out_of_range` when missing. | 500 instead of 400. |
| B25 | `:614` | SCI TLS validation disabled. | MITM risk on deposit link creation. |
| B26 | Withdrawal flow (`WithdrawalAPI.cpp:1250-1287`) | Provider HTTP calls run inside an open DB transaction holding a `FOR UPDATE` lock; on any error the approval is rolled back, including a decline whose provider-side state is uncertain. | Long-held locks; possible state divergence (provider created the payout, we rolled back to "requested" and the PRM can approve again ⇒ second payout with the same `paymentNo` — Interkassa may or may not reject duplicates). |
| B27 | `:1522, 1644` | `static const` local for the poll period inside the loop lambda. | Setting read once per process (harmless, confusing). |
| B28 | `InterkassaP2PPp.h:56`, `InterkassaP2PPp.cpp:1121-1134` — `checkInterKassaSignature` takes a non-const map and mutates it | Verification modifies the caller's data (`+`→space) before it is used elsewhere. | Side effect; the stored webhook `body.dump()` is unaffected only because it uses `body`, not the map. |
| B29 | `:1153` | Non-constant-time signature compare; MD5. | Minor; mandated by Interkassa SCI. |

---

## 9. Draft typed contract (for YAML specs)

Two external APIs.

### Enums

```yaml
IkInvoiceState:            # ik_inv_st; only "success" is acted upon by the old code
  - new
  - waitAccept
  - process
  - success
  - canceled
  - fail                   # values other than success are from Interkassa docs, not from code — verify
IkPaymentMethod: [card]
IkAction: [process]
IkInterface: [json]
IkWithdrawCalcKey: [psPayeeAmount]
IkWithdrawMethod: [card]
IkApiStatus: [ok, error]   # "ok" is the only value the code checks; "error" assumed
```

### A. SCI (deposits) — base URL `inter_kassa.deposit_api_address`

#### Operation: createPaymentForm

```yaml
method: POST
path: /                      # SCI root
body: form-urlencoded        # (old client claimed multipart, sent urlencoded)
request: IkPaymentRequest    # all strings on the wire
  ik_act: IkAction           # process
  ik_int: IkInterface        # json
  ik_co_id: string           # checkout id
  ik_pm_no: string           # our uuid
  ik_am: string              # amount, old code: integer UAH rounded up
  ik_cur: string             # UAH
  ik_desc: string
  ik_sub_acc_no: string      # player id
  ik_customer_first_name: string
  ik_customer_last_name: string
  ik_customer_phone: string  # may be empty
  ik_payment_method: IkPaymentMethod
  ik_payment_currency: string   # UAH
  ik_ia_u: url               # webhook
  ik_result_url: url
  ik_sign: base64-string     # base64(md5(values of ik_* sorted by key joined ":" + ":" + secret))
responses:
  200: IkPaymentResponse
    resultCode: i32          # 0 = success
    resultMsg: string        # "Success"
    resultData: IkResultData
      paymentForm: IkPaymentForm
        action: url          # redirect URL we hand to the client
        method: optional<string>          # ignored by old code
        parameters: optional<json>        # ignored by old code
```

#### Callback: depositNotification (we serve) `POST /public/interkassa/deposit_webhook`

```yaml
body: form-urlencoded
payload: IkDepositNotification     # all strings
  ik_co_id: string           # must equal our checkout id
  ik_co_prs_id: optional<string>
  ik_pm_no: string           # our uuid
  ik_inv_id: optional<string>
  ik_inv_crt: optional<string>     # datetime with spaces
  ik_inv_prc: optional<string>     # datetime with spaces
  ik_inv_st: IkInvoiceState
  ik_trn_id: string          # provider transaction id
  ik_co_rfn: optional<string>
  ik_desc: optional<string>
  ik_am: string              # decimal
  ik_cur: string             # ISO code
  ik_sign: base64-string     # signs every other field (old code: all fields except ik_sign)
  # Interkassa may send further ik_* fields (ik_ps_price, ik_customer_*, ...); all are signed
responses: 200 (empty) | 400 | 500
```

### B. REST withdraw API — base URL `inter_kassa.withdrawal_api_address` (confirm the base so the path is not doubled)

Common headers:

```yaml
Authorization: string        # secret; raw setting value (likely "Basic <base64(user_id:api_key)>")
Ik-Api-Account-Id: string    # old code passes the checkout id
Accept: application/json
```

#### Operation: createWithdrawal

```yaml
method: POST
path: /v1/withdraw
body: form-urlencoded
request: IkWithdrawRequest   # all strings
  amount: string             # old code: whole units
  currency: string           # base currency, e.g. USD
  action: IkAction           # process
  paymentNo: string          # our uuid
  purseId: string
  method: IkWithdrawMethod   # card
  useShortAlias: string      # "true"
  calcKey: IkWithdrawCalcKey # psPayeeAmount
  details[card]: string      # digits, no spaces
  details[phone]: string     # without country code and "+"
  details[first_name]: string
  details[last_name]: string
  details[document_id]: optional<string>   # PIX (unused)
  details[pix_key]: optional<string>       # PIX (unused)
  details[email]: optional<string>         # PIX (unused)
responses:
  200: IkWithdrawCreateResponse
    status: IkApiStatus
    code: i32
    message: string
```

#### Operation: listWithdrawalsByPaymentNo

```yaml
method: GET
path: /v1/withdraw
query: { paymentNo: string }
responses:
  200: IkWithdrawListResponse
    status: IkApiStatus
    code: i32
    data: array<IkWithdrawal>
```

#### Operation: getWithdrawal

```yaml
method: GET
path: /v1/withdraw/{transaction_id}
query: { transaction_id: u64 }
responses:
  200: IkWithdrawGetResponse
    status: IkApiStatus
    code: i32                # old poller: 0 = done, 43101 = pending, other = declined (unverified)
    data: IkWithdrawal
```

#### Model: IkWithdrawal (all strings in the old swagger)

```yaml
IkWithdrawal:
  id: string
  psTrnId: string
  purseId: string
  accountId: string
  coId: string
  paymentNo: string
  paywayId: string
  state: string              # payout state; enum values unknown from code
  result: string
  created: string            # datetime
  processed: string          # datetime
  payerWriteoff: string      # decimal
  payeeReceive: string       # decimal
  ikFee: string              # decimal
  ikPrice: string            # decimal
```
