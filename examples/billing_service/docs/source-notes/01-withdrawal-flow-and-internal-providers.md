# 01 — Withdrawal flow, Internal / InternalCrypto / Test providers (source notes)

Source: `services/account_service` at commit `b43f483e4` (branch `feature/double-entry-ledger`).
Purpose: a complete description of the existing withdrawal code so the `billing_service` port
keeps every behaviour. Read-only notes; nothing in the old service was changed.

Path aliases used in citations (all relative to `services/account_service/`):

| Alias | File |
| --- | --- |
| `WA` | `api/src/api/endpoints/deposit/WithdrawalAPI.cpp` (member functions of `AccountAPI`; there is no `WithdrawalAPI.h`, declarations live in `AH`) |
| `AH` | `api/include/api/AccountAPI.h` |
| `AA` | `api/src/api/AccountAPI.cpp` (middleware, route table, `extractFunds`) |
| `RV` | `api/src/api/RouteValidators.cpp` |
| `RU` | `api/src/api/utils/ResponseUtils.cpp` |
| `AE` | `api/src/api/ApiException.cpp` |
| `TG` | `api/src/api/TransactionGuard.cpp` |
| `TP` | `api/src/api/endpoints/deposit/TestsPaymentProviderAPI.cpp` |
| `IP` / `IPh` | `api/src/api/endpoints/deposit/InternalPp.cpp` / `api/include/api/endpoints/deposit/InternalPp.h` |
| `ICP` / `ICPh` | `api/src/api/endpoints/deposit/InternalCryptoPp.cpp` / `api/include/api/endpoints/deposit/InternalCryptoPp.h` |
| `WAL` | `api/src/api/endpoints/deposit/WithdrawalApprovalLookup.cpp` |
| `BP` | `api/src/api/endpoints/deposit/BasePp.cpp` |
| `PPM` | `api/src/api/endpoints/deposit/PaymentProviderMysqlImpl.cpp` |
| `BC` / `BCh` | `api/src/api/endpoints/balance/BalanceController.cpp` / `api/include/api/endpoints/balance/BalanceController.h` |
| `BS` | `api/src/api/endpoints/balance/BalanceStorageMysqlImpl.cpp` |
| `TPh` | `api/include/api/endpoints/balance/TransactionParams.h` |
| `TRU` | `api/src/api/utils/TransactionResponseUtils.cpp` |
| `PD` | `api/src/api/endpoints/admin/PlayerData.cpp` |
| `IK` | `api/src/api/endpoints/deposit/InterkassaP2PPp.cpp` |
| `TO` | `api/src/api/event_processor/TrafficObserver.cpp` |
| `NS` | `api/src/api/endpoints/notifications/NotificationsSender.cpp` |
| `ST` | `api/src/api/Settings.cpp` |
| `SW` | `api/swagger.yaml` |
| `WEC` / `WECc` | `api/engine/include/engine/api/WithdrawalErrorCode.h` / `api/engine/src/WithdrawalErrorCode.cpp` |
| `DEC` | `api/engine/include/engine/api/DepositErrorCode.h` |
| `TT` / `TTc` | `api/engine/include/engine/api/TransactionType.h` / `api/engine/src/TransactionType.cpp` |
| `UBR` | `games/engine/include/engine/game/UpdateBalanceReason.h` |
| `PP` | `api/engine/include/engine/api/PaymentProvider.h` |
| `DB` | `api/ddl2cpp/account_db.sql` (generated current schema dump) |
| `M/` | `api/migrations/` |

Money is `money_t = std::int64_t` in minor units (cents/kopecks) (`games/engine/include/engine/game/utils/Util.h:144`).

---

## 0. Cross-cutting mechanics you must know first

### 0.1 Withdrawal = a chain of `transaction` rows sharing one `uuid`

There is no withdrawal table. A withdrawal is the set of `transaction` rows with the same `uuid`;
its **status is the `type_id` of the row with the highest `id`** for that uuid
(`BS:374-382` `getPreviousTransactionTypeId`; `WA:2952-2955`). Every state change *inserts* a
new row (`BC:769-873` `saveTransaction`); rows are never updated. The first row
(`type_id = 9`, `WithdrawalRequestedByPlayer`) is "the original request" and holds the request
JSON in `request_to_payment_provider` (`WA:47-62`, `WA:913-930`).

`saveTransaction` writes only: `uuid, player_id, type_id, amount, money_type_id, currency_id`
plus optional `fee, country_tax, payment_provider_id, player_payment_method_id,
payment_provider_transaction_id (externalTransactionId), request_to_payment_provider,
payment_provider_response, resolution_id (if != Invalid), commentary` (`BC:792-843`).
`cardHolderName/phoneNumber/cryptoWallet/pix/documentId` from `TransactionParams` are **not
persisted** in the row — they only go into the observer event payload (`BC:845-869`).
`TransactionParams::transactionId` is **ignored** by `saveTransaction` (only AdMob uses it,
`BC:489`). A missing uuid argument means "generate a new uuid" (`BC:788`).

Every `saveTransaction` also enqueues a durable `PlayerTransaction` observer event in the same DB
transaction (outbox) (`BC:862-869`; `api/src/api/event_processor/ObserverEventProcessor.cpp:37-66`).
For `WithdrawalRequestedByPlayer` rows the TrafficObserver enqueues a `WithdrawalRequested` event on
the RabbitMQ routing key `rabbitmq.withdrawal_requested_routing_key`, event id = uuid (`TO:139-144`).

### 0.2 Balance operations (which `UpdateBalanceReason` moves what)

`BalanceController::updateBalance` dispatches on `UpdateBalanceParams::reason` (`BC:194-380`).
Columns: `balance.available`, `balance.pending_withdrawal` (`DB` table `balance`).
`A` = row amount, `fee`/`tax` = optional extras. Each mutating op also writes a `balance_audit` row.

| Reason (id, `UBR` line) | Function | available | pending_withdrawal | Guard |
| --- | --- | --- | --- | --- |
| `WithdrawalRequestByPlayer` (41, UBR:71) | `withdrawalRequestByPlayer` BC:1101-1165 | `-(A+fee+tax)` | `+(A+fee+tax)` | throws `logic_error` if `available < A+fee+tax` (BC:1114-1122) — uses an unlocked read (BS:100-115) |
| `WithdrawalApproveByPrm` (7), `WithdrawalApproveByRiskManager` (90), `WithdrawalRequestApproveByPp` (30), `WithdrawalRequestedByPlayerFail` (42), `WithdrawalWebhookQueueByPp` (47) | `saveTransaction` only, BC:274-297 | 0 | 0 | none (`WithdrawalRequestApproveByPp` also skips the "balance row must exist" check, BC:208) |
| `WithdrawalDeclineByPrm` (8), `WithdrawalRejectByRiskManager` (91) | `withdrawalDeclineByPrm` BC:1206-1256 | **0** | `-A` | none. **Confiscation**: money leaves pending and is NOT returned (the `TT:28` comment "pending_withdrawal -> available" is wrong). Fee/tax ignored. |
| `WithdrawalCancelByPlayer` (9), `WithdrawalCancelByPrm` (55), `WithdrawalCancelByRiskManager` (92), `WithdrawalCurrencyToPpCurrencyConversionFail` (32), `WithdrawalCurrencyFromPpCurrencyConversionFail` (45), `WithdrawalWebhookDeclineByPp` (27), `WithdrawalApproveByPrmFail` (43, unused UBR:73) | `withdrawalCancel` BC:1258-1313 | `+(A+fee+tax)` | `-(A+fee+tax)` | none — pending may go negative. fee/tax come from **`UpdateBalanceParams`**, not `TransactionParams` |
| `WithdrawalApproveByPp` (44, UBR:74) — "paid out" | `withdrawalWebhookRequestApproveByPaymentProvider` BC:1315-1379 | 0 | `-(A+fee+tax)` | throws if `pending < A+fee+tax`. fee/tax come from **`TransactionParams`** (BC:343-352) |
| `WithdrawalRequestDeclineByPp` (31) | InterKassa: `withdrawalRequestDeclineByInterKassaPaymentProvider` BC:1381-1435 (`+A`/`-A`, no fee); others: `withdrawalCancel` (BC:355-364) | `+A` or `+(A+fee+tax)` | `-A` or `-(A+fee+tax)` | none |

`BalanceStorageMysqlImpl::updateBalance` is a plain `UPDATE balance SET available += ?, pending_withdrawal += ?`
with no lower-bound guard and no `SELECT ... FOR UPDATE` anywhere in the balance code (`BS:542-576`; `BS:100-115`).
`BalanceController::withdrawalApproveByPrm` (BC:1167-1204, checks pending) exists but is **not reachable** — reason
`WithdrawalApproveByPrm` is routed to plain `saveTransaction` (BC:274).

### 0.3 Transactions and locks

* `TransactionGuard` (`TG`): starts a transaction only if none is active on the connection
  (`m_OwnedTransaction`); `commit()` only commits if owned; destructor rolls back if owned and still
  active. **Nested guards are no-ops** — an inner `commit()` does nothing; the outer guard decides.
* `sqlpp11` MySQL `commit_transaction()` throws `"MySQL: Cannot commit a finished or failed transaction"`
  when no transaction is active (conan `sqlpp11/mysql/connection.h:464-472`). Relevant to the V1 request bug (§9).
* `AccountAPI::m_TransactionMutex` — one **process-local** static `std::mutex` (`WA:348`, `AH:1212`), held by
  risk review, PRM approve (V1/V2), PRM decline, PRM cancel, player cancel. Not held by player request
  (V1/V2), hints, or any webhook.
* `lockLatestWithdrawalTransactionForUpdate(db, uuid)`: `SELECT id FROM transaction WHERE uuid=? ORDER BY id DESC LIMIT 1 FOR UPDATE`;
  throws `BadRequest(NoRequestedTransactionsToApproveWithdrawalByPrm=9, "transaction not found")` if empty (`WA:332-340`).

### 0.4 Response envelopes

* 200: `fireOkResponse(json)` → `Content-Type: application/json`, body = json; `fireOkResponse()` without body →
  200, empty body, JSON content type (`RU:44-76`).
* 400: `BadRequestException(code, description[, data])` → `{"error":{"code":<int>,"description":"..."}}` merged with
  `data` keys (existing `error` key wins because `json::insert` does not overwrite) (`AE:5-14`; `RU:32-42`).
* 500 via `fireInternalError(msg)`: body is always `{"error":{"code":0,"description":"internal error"}}`
  (details only in log) (`RU:7-18`). 500 via `fireDetailedInternalError(json)`: the json is returned verbatim (`RU:20-30`).
* Malformed JSON body (`BodyValidator`, `AuthorizationBodyPermissionsValidator`): 400 `{"error":"body is not a valid json: <body> -> <what>"}` (`AA:511-555`).
* Missing/invalid player JWT: 401 `{"error":{"code":0,"description":"requires authorization"}}`; missing permission: 403
  `{"error":{"code":0,"description":"requires permissions"}}` (`AA:680-718`).
* `/private/*` without valid `X-Auth-Token`: 401 `{"error":"invalid auth token: <echoed token>"}` (`AA:102-118`).
* All 400/500 responses log request resource, `X-Request-Id`, query, full **request body** and response (`RU:13`, `RU:27`, `RU:39`).

### 0.5 Error code integers

Codes are emitted as plain integers; three unrelated enums share the integer space.

`WithdrawalErrorCode` (`WEC:8-44`): 0 InvalidWithdrawalErrorCode, 1 FundsExtractionFailed, 2 WithdrawalPreparationFailed,
3 IncorrectWithdrawalWebhookStatus, 4 WithdrawalNoTransactionUuid, 5 NoPaymentProviderWithdrawalError,
6 GlobalWithdrawalLimitError, 7 WithdrawalPaymentProviderLimitError, 8 WithdrawalLowBalanceLimitError,
9 NoRequestedTransactionsToApproveWithdrawalByPrm, 10 InterKassaWithdrawalApprovalFailed, 11 InterKassaWithdrawalDeclinationFailed,
12 TestPaymentProviderWithdrawalApprovalFailed, 13 TestPaymentProviderWithdrawalDeclinationFailed,
14 WithdrawalMandatoryRemainderLimitError, 15 StatusExtractionFailed, 16 WithdrawalDataExtractionFailed,
17 WithdrawalDocumentIdExtractionFailed, 18 FourBillTransactionFindError, 19 WithdrawalInsufficientData,
20 WithdrawalAlreadyFinished, 21 WithdrawalCurrencyConversionFailed, 22 WithdrawalEmailOfPlayerNotFound,
23 PlayerInLudomanDatabase, 24 PlayerInLudomanDatabaseCheckFailedDueToInternalError,
25 PlayerInLudomanDatabaseCheckFailedDueToExternalError, 26 WithdrawalCardNotMatchingDeposit, 27 WithdrawalZeroFundsAmount,
28 WithdrawalInvalidPaymentProviderId, 29 WithdrawalInvalidCardNumber, 30 WithdrawalNoDeposits,
31 WithdrawalInvalidPaymentMethodId, 32 Count. Underlying type `uint_fast8_t`.

`DepositErrorCode` values used by withdrawal code (`DEC:8-47`): 3 FundsInvalidCurrency, 4 DepositPreparationFailed,
5 InvalidPaymentProviderId, 6 ZeroFundsAmount, 10 IncorrectPreviousTransactionTypeId, 11 IncorrectNewTransactionTypeId,
12 NoRequestedTransactionsToApproveDepositWebhook, 13 IncorrectDepositWebhookStatus, 15 InvalidCardNumber,
16 DepositCurrencyConversionFailed, 23 DepositNoTransactionUuid.
`SignUpErrorCode::EmptyXRealIp` = 24 (`api/engine/include/engine/api/SignUpErrorCode.h`).

`RequestPaymentProviderErrorCode` (`api/engine/include/engine/api/RequestPaymentProviderErrorCode.h:7-10`): single value
`MoneyConfigExtractionFailed = 0`; only `#include`d by `Generic.cpp:21`, never used.
`UpdatePaymentProviderErrorCode` (`.../UpdatePaymentProviderErrorCode.h:7-10`): single value `InvalidPaymentProvider = 0`;
used once by `PUT /private/payment_provider` (`api/src/api/endpoints/deposit/Generic.cpp:103`) — code 0 is
indistinguishable from "generic".

`WithdrawalErrorCodeTools::toString` (`WECc:22-56`) has no entries for 10, 11, 12, 13, 22 (they stringify as `"Invalid"`),
and maps 16 to `"WithdrawalPixExtractionFailed"` (`WECc:37`, `WECc:73`). `fromInt` maps `>= 32` to 0 (`WECc:12-20`).

### 0.6 Body field parsing rules

`extractFunds(body)` (`AA:1238-1270`): reads top-level `money_type` (uint, `MoneyType`: 1 RealMoney, 2 PlayMoney, …),
`currency` (uint, `Currency`: 1 GBP, 2 EUR, 3 USD, 6 UAH, 10 BRL, 11 ARS, 12 USDT, …) and `amount` (int64 minor units);
returns nullopt if money type or currency is `Invalid`/unknown or `amount` is missing or exactly `-1`. Enum conversions go through
`fromInt(uint_fast8_t)`, so values are truncated modulo 256 before validation (e.g. `payment_provider_id = 262` → 6 = `Test`).
`nlohmann::json::value(key, default)` throws `type_error` if the key exists with an incompatible type → in most handlers this
lands in `catch (std::exception)` → generic 500.

---

## 1. Route registration (who calls what)

All routes are registered in `AccountAPI::setupRoutes` (`AA:1104`, `AA:1142-1176`). Validators (`RV`):
`AuthorizationBodyPermissionsValidator` = player JWT (`Authorization` header) + JSON body + permission bit (`RV:397-414`);
`BodyValidator` = JSON body only; `OrderedBodyValidator` = order-preserving JSON body; `ZeroValidator` = nothing.
Global middleware: every path containing `/private/` requires header `X-Auth-Token == api.auth_token` (one shared service token,
plain `==` compare) (`AA:100-120`, `AA:756-759`). `/public/*` webhook routes have **no** authentication at the router.

| # | Method + path | Handler | Caller | Auth |
| --- | --- | --- | --- | --- |
| 1 | `POST /public/withdrawal` | `requestWithdrawalByPlayer` (V1) WA:415 | player app | JWT + `Permissions::Withdraw` (0x20) — AA:1155-1156 |
| 2 | `POST /public/v2/request_withdrawal` | `requestWithdrawalByPlayerV2` WA:626 | player app | JWT + Withdraw — AA:1157-1159 |
| 3 | `POST /public/withdrawal/hints` | `requestWithdrawalHints` WA:2680 | player app | JWT + Withdraw — AA:1169-1171 |
| 4 | `POST /public/cancel_withdrawal` | `cancelWithdrawalByPlayer` WA:2438 | player app | JWT + Withdraw — AA:1166-1168 |
| 5 | `POST /private/withdrawal_risk_review` | `reviewWithdrawalByRiskManager` WA:827 | support Telegram bot (Risk Manager) | X-Auth-Token — AA:1160 |
| 6 | `POST /private/withdrawal_approve` | `approveWithdrawalByPrm` (V1) WA:1038 | backoffice (PRM/FinDir/Admin) | X-Auth-Token — AA:1161 |
| 7 | `POST /private/v2/withdrawal_approve` | `approveWithdrawalByPrmV2` WA:1688 | backoffice | X-Auth-Token — AA:1162 |
| 8 | `POST /private/withdrawal_decline` | `declineWithdrawalByPrm` WA:2228 | backoffice | X-Auth-Token — AA:1164 |
| 9 | `POST /private/cancel_withdrawal` | `cancelWithdrawalByPrm` WA:2399 | backoffice | X-Auth-Token — AA:1165 |
| 10 | `POST /public/testpp/withdrawal_webhook` | `processTestPaymentProviderWithdrawalWebhook` TP:454 | tests (fake provider) | **none** — AA:1172 |
| 11 | `GET /public/fourbill/withdrawal_webhook/:external_transaction_id` | `processFourBillWithdrawalWebhook` WA:1806 | 4bill | none — AA:1173 |
| 12 | `POST /public/insideex/withdrawal_webhook` | `processInsideExWithdrawalWebhook` WA:1927 | InsideEx | none (checks inside provider class) — AA:1174 |
| 13 | `POST /public/payplay/withdrawal_webhook` | `processPayplayWithdrawalWebhook` WA:2011 | Payplay | none (checks inside provider class) — AA:1175 |
| 14 | `POST /public/payplace/withdrawal_webhook` | `processPayplaceWithdrawalWebhook` WA:2089 | Payplace (MTB) | `x-signature` checked in handler — AA:1176 |
| 15 | `POST /public/testpp/deposit_webhook` | `processTestPaymentProviderDepositWebhook` TP:255 | tests | **none** — AA:1142 |
| 16 | `POST /private/payment_providers_info` | `getPaymentProvidersInfo` TP:613 | internal | X-Auth-Token **and** player JWT (`AuthorizationValidator`) — AA:1104 |
| 17 | `POST /public/internal/deposit_webhook` | `processInternalDepositWebhook` → `InternalPp::processDepositWebhook` | ? (manual/internal) | **none** — AA:1145 |

Related, other slices: `POST /private/deposit_approve` (AA:1163), `GET /public/limits/global_withdrawal_deposit_limits` (AA:1085,
DepositAPI.cpp:731), `GET /public/payment_providers` (AA:1129-1133, returns per-provider `min_withdrawal` = current withdrawal step,
`max_withdrawal`, `withdrawal_fee_ratio`, `withdrawal_fee_funds`, `withdrawal_hints`; Generic.cpp:215-260),
`POST|PUT /private/payment_provider` (AA:1015-1016; edits `withdrawal_steps`, `max_withdrawal`, `default_withdrawal`, `withdrawal_hints`).

Swagger documents 1-10 (`SW:6379-6720`, `SW:5970-5995`); see §8 for divergences.

---

## 2. Endpoints in detail

### 2.1 `POST /public/v2/request_withdrawal` — player creates a withdrawal (current path)

Request (`WA:638-734`; swagger `WithdrawalPaymentParamsV2` SW:13147):

| Field | Type | Required | Validation / use |
| --- | --- | --- | --- |
| `money_type` | uint | yes | via `extractFunds`; else 400 `FundsExtractionFailed`(1) "failed to extract funds from body" (WA:638-642). Not restricted to RealMoney. |
| `currency` | uint | yes | same |
| `amount` | int64 minor units | yes | `<= 0` → 400 `WithdrawalZeroFundsAmount`(27) (WA:644-648) |
| `payment_provider_id` | uint | yes | `Invalid`/unknown → 400 `WithdrawalInvalidPaymentProviderId`(28) (WA:650-654) |
| `card_number` | string | only for `Internal`(7) | `Internal` with empty card → 400 `WithdrawalInvalidCardNumber`(29) (WA:701-704). Swagger marks it required for all. |
| `iban` | string | only for `PayplaceIban`(18) | empty → 400 code **15** = `DepositErrorCode::InvalidCardNumber` "invalid \"iban\" field" (WA:706-709) |
| `payment_method_id` | uint (optional) | no | see below (WA:659-699) |
| `card_holder_name`, `phone_number`, `crypto_wallet` | string | no | passed to `TransactionParams`/notification; not persisted as columns (§0.1) (WA:724-726) |
| anything else (`pix`, `document_id`, `cbu_cvu`, test flags…) | any | no | kept because the whole body is persisted and later re-read by `getWithdrawalParametersV2` (WA:2553-2561) |

`payment_method_id` resolution (WA:659-699): `SELECT payment_account, payment_provider_id FROM player_payment_method WHERE player_id=:me AND id=:pm`.
Errors, all 400 `WithdrawalInvalidPaymentMethodId`(31): not found ("payment method not found for this player"); provider mismatch
("payment method's provider does not match \"payment_provider_id\""); `payment_account` NULL/empty ("payment method has no stored requisite");
`payment_account` contains `'+'` (it is a `prefix+suffix` mask, not a full PAN/IBAN) ("payment method has no full stored requisite, please provide it explicitly").
On success the stored account overrides `iban` (if `usesIbanRequisite(provider)` — only `PayplaceIban`, `api/engine/src/PaymentProvider.cpp:82-85`) else `card_number`.

Steps:

1. Pool connection, `BalanceController` (WA:633-634). `generateUuid()` result is unused (WA:636).
2. Validation above, then `balance = getBalance(player, moneyConfig)` (optional; dereferenced unchecked at WA:717) (WA:711).
3. `externalId = iban` for IBAN providers else `card_number` (WA:714).
4. `checkLimits(player, *balance, WithdrawalRequestByPlayer, {moneyConfig, amount}, provider, {}, externalId)` (WA:716-722) — rules in §4.
5. Header `X-Real-Ip` read (WA:727). `requestBody = body + {"X-Real-Ip": ip, "iban": resolvedIban, "card_number": resolvedCard}` (WA:729-734).
6. If `corrected < amount` (WA:736): open guard, insert failure row via `updateBalance` reason `WithdrawalRequestedByPlayerFail` (no balance change),
   type 10 `WithdrawalRequestedByPlayerFailed`, provider, **new uuid**, request = `requestBody`, response = error description
   `"request failed due to limit[<ErrorCodeName>] -> requested: <amount>, allowed: <corrected>"`, commit (WA:738-765). Then 400 with
   `code = m_WithdrawalErrorCode` and extra top-level `id`, `uuid` of the failure row (WA:767-771).
7. Else guard; `updateBalance` reason `WithdrawalRequestByPlayer`, type 9, `fee`/`getCountryTax` unset (stored 0), provider, no
   `player_payment_method_id` (even when `payment_method_id` was given), new uuid, request = `requestBody` (WA:774-797). Balance: **hold**
   `available -= amount; pending_withdrawal += amount`. Commit (WA:798).
8. After commit: `notifyBalanceUpdated(player, WithdrawalRequestByPlayer, uuid, …, cardHolderName, phoneNumber, cryptoWallet)` (WA:800-810) →
   in-memory push notification `{"Type":"BalanceUpdatedNotification","balances":…,"reason":"…","uuid":…, ...}` (BC:3478-3534; NS:19-23).
9. 200 `{"id": <row id>, "uuid": "<withdrawal uuid>"}` (WA:811).

Also emitted (inside the commit): observer `PlayerTransaction` + `WithdrawalRequested` outbox events (§0.1).
Errors: any `std::exception` (incl. `logic_error` "not enough money" from BC:1114-1122, JSON type errors) → 500 generic (WA:817-824).

### 2.2 `POST /public/withdrawal` — V1 player request (legacy "mandatory methods" model)

Request (`WA:427-474`; SW:13123 `WithdrawalPaymentParams`): `money_type`, `currency`, `amount`, `payment_provider_id` (validated but
**not used for routing**), optional `withdrawal_method_id` (player_payment_method id).
Errors: 400 `FundsExtractionFailed`(1); `amount <= 0` → 400 code **6** (`DepositErrorCode::ZeroFundsAmount`) (WA:433-437);
invalid provider → 400 code **5** (`DepositErrorCode::InvalidPaymentProviderId`) (WA:439-443).

Steps:

1. `mandatory = getMandatoryWithdrawalMethods(player, moneyConfig)` (WA:450; algorithm §4.6).
2. `remaining = amount - Σ mandatory.funds` (WA:402-413, 453).
   * `remaining > 0`: `withdrawal_method_id` required → else 400 `GlobalWithdrawalLimitError`(6) "missed field \"withdrawal_method_id\"";
     must be the player's `player_payment_method` → else 400(6) "requested payment method and offered by the system differ";
     append `{method, provider, data, remaining}` (WA:454-474).
   * else keep mandatory methods FIFO until `amount` is covered, last one trimmed to the residue (WA:475-500).
3. Compress: consecutive entries whose `json(data).account` string is equal are merged (funds summed, first entry's provider kept) (WA:502-517).
   `json_t::parse(data)` throws on non-JSON `data` (e.g. `''`) → 500.
4. For each compressed entry: `checkLimits(..., entry.funds, entry.provider, {})` with **no externalId** (WA:521-530). If `corrected < entry.funds`: guard,
   failure row type 10 with reason `WithdrawalRequestedByPlayerFail`, amount = **total `*funds`** (not the entry's), request = `body.dump()`, response =
   `"request failed due to a payment provider withdrawal limit -> requested: X, allowed: Y"`; commit; 400 with
   `{"error":{...}, "withdrawals_info":[{"id","uuid"}]}` (WA:531-570).
5. One guard; for each entry: `updateBalance` reason `WithdrawalRequestByPlayer`, type 9, provider and `player_payment_method_id` of the entry,
   new uuid per entry, request = `body.dump()`; **`transactionGuard.commit()` inside the loop** (WA:573-606) — see bug §9.1.
6. `notifyBalanceUpdated(..., transactionInfo.second, ...)` where `transactionInfo` is the outer, never-assigned pair → empty uuid (WA:519, 608-609).
7. 200 `{"withdrawals_info":[{"id","uuid"}, ...]}` (WA:610).

### 2.3 `POST /public/withdrawal/hints` — what the player may withdraw and where

Request: `Funds` (`money_type`, `currency`, `amount`) (SW:6530-6556). `amount = 0` means "give me the maximum" (WA:2781-2786).

Steps (WA:2680-2857):

1. `extractFunds` → 400(1) on failure.
2. `allowed = getAllowedWithdrawalAmountByGlobalLimits` = min over configured windows of `limit - Σ amount of type 16 rows since now-window`
   (can be negative; `INT64_MAX` and type `Invalid` if no limits) (WA:2567-2599). `amount > allowed` → 400 `GlobalWithdrawalLimitError`(6)
   "failed due to global withdrawal limit exceeded" (WA:2698-2701).
3. `mandatory = getMandatoryWithdrawalMethods`; each `m_Account` replaced by `json(data).account` (WA:2707-2713).
4. If mandatory non-empty and `remaining > 0`: candidate optional methods = **every** `DepositWebhookApprovedByPaymentProvider` transaction of the player
   joined to its payment method (no currency/money-type filter, one entry per deposit row, duplicates possible), each with funds = remaining
   (WA:2729-2739). Drop those failing `checkLimits(remaining)` (except the method equal to the last mandatory one) into
   `inadmissible_optional_methods` `{id, account, limit: crossedLimit, payment_provider_id}`; `cleared_withdrawal_methods = [{id, account}]` (WA:2741-2777).
5. Else: trim mandatory methods FIFO to `amount` (or `allowed` when `amount==0`), then drop those failing `checkLimits` into `inadmissible_mandatory_methods` (WA:2779-2836).
6. 200: `{"mandatory_withdrawal_methods":[{deposit_id, player_payment_method_id, payment_provider_id, account, funds}], "allowed_withdrawal_amount": int,
   "inadmissible_mandatory_methods":[…], "inadmissible_optional_methods":[…], "limit_name":"Daily|Weekly|Monthly|Invalid"[, "cleared_withdrawal_methods":[…]]}`
   (WA:2838-2843; `to_json(WithdrawalInfo)` WA:350-357). Read-only (but `checkLimits` can log the player out on a Ludoman hit, §4.1).

### 2.4 `POST /public/cancel_withdrawal` — player cancels

Request: `{"withdrawal_request_uuid": string}` (required; `body.at` → missing/non-string gives 400 code **1** with the nlohmann message, WA:2445, 2484-2487);
empty → 400 `WithdrawalNoTransactionUuid`(4) (WA:2446-2449).

Steps: lock `m_TransactionMutex` (WA:2452); select latest row of that uuid **owned by the caller** among withdrawal types
(`TTc:51-75`) (WA:2459-2464); if its type != 9 → 400 code 10 `IncorrectPreviousTransactionTypeId` "inappropriate previous transaction type state id: N"
(WA:2466-2470); none → 400(9) "transaction not found" (WA:2474-2477). Then `cancelWithdrawalImpl(originalId, WithdrawalCancelledByPlayer(13), WithdrawalCancelByPlayer)` (WA:2479-2480). 200 empty.

`cancelWithdrawalImpl` (WA:2310-2397), shared by player/PRM/risk cancel, on its **own pool connection**:
read the row by id (amount, fee, country_tax, provider, method, player) → guard → `lockLatestWithdrawalTransactionForUpdate(uuid)` →
`isTransitionAllowed(newType)` (400 code 10 if not) → `updateBalance` reason as given, `TransactionParams{type, fee, …, provider, method, uuid, response=comment}`
and `UpdateBalanceParams{reason, amount, …, fee, …, countryTax}` → **release** `available += amount+fee+tax; pending -= amount+fee+tax` (BC:1258-1313) →
commit → `notifyBalanceUpdated(reason, uuid)`. BadRequest is re-thrown as BadRequest (extra data dropped); other errors → `InternalErrorException(0, what)`.
No email is sent on cancellation (the cancellation email helper is dead code, WA:3045-3071).

### 2.5 `POST /private/withdrawal_risk_review` — Risk Manager terminal decision (support bot)

Request (WA:831-873; SW:13263 `WithdrawalRiskReviewParams`):

| Field | Type | Rule |
| --- | --- | --- |
| `action` | string | exactly `APPROVED`, `REJECTED`, `CANCELLED` (case-sensitive, `api/engine/src/RiskManagerReviewAction.cpp:33-42`). Missing → 400(19) "missing risk manager action"; other → 400(19) "invalid risk manager action" (WA:75-86) |
| `withdrawal_request_uuid` | string | empty/missing → 400 `WithdrawalNoTransactionUuid`(4) "withdrawal identifier not found" (WA:869-873) — checked **after** the comment rule |
| `actor_tg_id` | **string** | `stoull`; unparsable → ignored (WA:105-120). A JSON number here throws `type_error` → 500 (WA:835) |
| `reviewed_by` | number or string | alias used only if `actor_tg_id` missing/unparsable; negative ints ignored (WA:122-141, 837-840) |
| `comment_object` | object or string | preferred structured comment (WA:841-848) |
| `comment` | string or legacy object | used only if `comment_object` absent (WA:849-856) |
| `fail_funds_conversion`, `fail_withdrawal_preparation` | bool | only for provider `Test` on APPROVED (WA:1652-1653) |

Comment parsing `parseManagerCommentObject(node, op)` (WA:143-212), `op` = `WithdrawalApprovedByRiskManager` | `WithdrawalRejectedByRiskManager` |
`WithdrawalCancelledByRiskManager` (WA:244-260):
* string → `text`; canonical `{"entries":[{"op":op,"text":text}]}` (entry omitted if text empty);
* object with array `entries` → canonical entries = given entries; the **last object entry** is the "latest": `text` taken from it, its `op` is overwritten
  with `op`, its `tg_manager_id` normalised to an unsigned int if parsable; if no entry is an object → comment treated as absent (nullopt);
* object without `entries` → `text`, `tg_manager_id` → one canonical entry if either is present;
* other types → nullopt. `actor_tg_id` falls back to the comment's `tg_manager_id` (WA:844-855).
REJECTED and CANCELLED require non-empty `text` → else 400(19) "comment is required for risk manager reject/cancel" (WA:88-103, 858-862).

Stored review envelope (`payment_provider_response` of the outcome row) (WA:214-242):
`{"entries":[...], "stage":"risk_manager_review", "action":"APPROVED|REJECTED|CANCELLED", "source":"support_bot", "terminal":true[, "actor_tg_id":N]}`;
every object entry without `tg_manager_id` gets `tg_manager_id = actor_tg_id` (when known).

Action → persisted type / balance reason (single converged lane, WA:262-283):
APPROVED → `WithdrawalApprovedByPrm`(11)/`WithdrawalApproveByPrm`; REJECTED → `WithdrawalDeclinedByPrm`(12)/`WithdrawalDeclineByPrm`;
CANCELLED → `WithdrawalCancelledByPrm`(29)/`WithdrawalCancelByPrm`. The `*ByRiskManager` types (66-68) are **never written** by current code.

Steps: lock mutex (WA:864); read latest row of uuid (id, uuid, player, type, money, currency, amount, method, provider, fee, country_tax) → none → 400(9) (WA:875-895);
`funds = {money_type, currency, amount}` of the **latest** row (WA:900-901).

* APPROVED (WA:905-965): header `X-Real-Ip` required unless `ip_data.api_key == "INVALID_IP_DATA_API_KEY"` → 400 code 24 (SignUp `EmptyXRealIp`) "X-Real-Ip is empty";
  original request row id (first type-9 row) → else 400(9) "original withdrawal request not found"; its `request_to_payment_provider` must be non-empty → else 400(19)
  "missing 'request_to_payment_provider' data"; parse it (`requestToPp`). Guard + `FOR UPDATE` lock; `isTransitionAllowed(WithdrawalApprovedByPrm)` → 400(10).
  Insert type 11 (reason `WithdrawalApproveByPrm`, no balance change) with `fee = latest.fee`, provider, method, uuid, response = review envelope.
  Then `finalizeWithdrawalApproval(...)` (§2.7) — commits only if the provider step succeeds; response is provider-specific.
* REJECTED (WA:967-1003): guard + lock + transition check; `finalizeWithdrawalDecline` (WA:1218-1234): insert type 12 with reason `WithdrawalDeclineByPrm` →
  **confiscate** `pending -= amount` (available unchanged) → commit → 200 `{"terminal":true}` → async decline email with `comment = text` (WA:3017-3043).
* CANCELLED (WA:1005-1016): original id → `cancelWithdrawalImpl(originalId, WithdrawalCancelledByPrm, WithdrawalCancelByPrm, envelope)` (amount/fee/tax of the **original**
  row; release) → 200 `{"terminal":true}`.

### 2.6 `POST /private/v2/withdrawal_approve` — PRM/FinDir/Admin approve (current)

Request (SW:13533): `withdrawal_request_uuid` (string), `comment` (string, optional in code), `fail_funds_conversion`, `fail_withdrawal_preparation` (Test only).

Steps (WA:1688-1804): `X-Real-Ip` rule as in 2.5 (400 code 24) (WA:1692-1696); lock mutex; key missing → 400 **`WithdrawalPreparationFailed`(2)** "has not identifier for transaction"
(WA:1703-1706); empty → 400(9); `SELECT * … ORDER BY id DESC` (all rows) → empty → 400(9) (WA:1715-1719); guard + lock + `isTransitionAllowed(11)` → 400(10);
original row id + non-empty `request_to_payment_provider` (400(9) / 400(19)); insert type 11 (reason `WithdrawalApproveByPrm`, `fee = latest.fee`, response = **plain `comment` text**,
not an envelope) (WA:1754-1783); `finalizeWithdrawalApproval` (WA:1785-1786).

### 2.7 `finalizeWithdrawalApproval` — provider payout dispatch (WA:1236-1686)

`getWithdrawalParametersV2(db, originalRequestId)` (WA:2530-2565) builds `WithdrawalParameters` from the **original row** + its persisted request JSON:
`playerId`, provider (from row), `depositId = originalRequestId`, `playerPaymentMethodId`, `paymentProviderId`, `account = request.iban`, `cardNumber = request.card_number`,
`cardHolderName`, `phoneNumber`, `cryptoWallet`, `pix`, `documentId`, `email` (= `email.name` via `email_per_player_link` with both `archived_at IS NULL`, LEFT JOIN, first row),
`cbuCvu = request.cbu_cvu`, `funds = original row money/currency/amount`. Missing keys → `""`.
The customer IP passed to providers is `requestToPp["X-Real-Ip"]` — **the player's IP at request time**, not the approver's.

Per provider (`std::get<1>` = provider of the original row):

| Provider (id) | Call | Error detection → result | Notify reason after commit |
| --- | --- | --- | --- |
| InterKassa (5) | `InterkassaP2PPp{db}.requestWithdrawal(params, txInfo, ip)` (WA:1250-1291) | `contains("error")` or `(is_array && [0].contains("error"))` → 500 detailed, no commit | `WithdrawalApproveByPp` |
| FourBillPix (13) | `FourBillPixPp{db}.requestWithdrawal` (WA:1294-1335); **`pix` argument is `m_DocumentId`** (WA:1306) | `contains("error")` → 500 detailed | `WithdrawalRequestApproveByPp` (+ holder/phone/wallet) |
| FourBillMercadoPago (17) | `FourBillMercadoPagoPp{db}.requestWithdrawal` (WA:1337-1378) | same | `WithdrawalRequestApproveByPp` |
| InsideEx (15) | `InsideExPp{db}.requestWithdrawal` (WA:1380-1421) | same | `WithdrawalRequestApproveByPp` |
| Payplay (16) | `PayplayPp{db}.requestWithdrawal` (WA:1423-1464) | same | `WithdrawalRequestApproveByPp` |
| PayplaceIban (18) | KYC personal data required (`KycAidClient{db}.getPlayerPersonalData`) else **throws** 400(19) "missing KYC personal data for playerId: N"; overrides `cardHolderName = kyc.full_name`, `documentId = kyc.document_id`; `PayplaceIbanPp{db}.requestWithdrawal` (WA:1466-1516) | `contains("error")` | `WithdrawalRequestApproveByPp` |
| PayplaceCard (19) | same KYC rule; `PayplaceCardPp{}` (no db) `.requestWithdrawal` (WA:1518-1568) | same | `WithdrawalRequestApproveByPp` |
| Internal (7) | `InternalPp{db}.approveWithdrawalByPrm(params, txInfo)` (WA:1570-1604) — exceptions propagate | — | `WithdrawalApproveByPrm` (with funds) |
| InternalCrypto (12) | `InternalCryptoPp{db}.approveWithdrawalByPrm` (WA:1606-1641) | — | `WithdrawalApproveByPrm` (+ holder/phone/wallet) |
| Test (6) | `prepareTestsPaymentProviderWithdrawal(..., commitImmediately=false)` (WA:1643-1678) | empty uuid → handler already responded; return without commit | `WithdrawalApproveByPp` |
| anything else | `throw std::logic_error("... no such payment provider [N] available for transaction id: M")` → 500 generic, rollback (WA:1680-1684) | | |

On success: `commitWithdrawalMutation` (= `guard.commit()`) → `notifyBalanceUpdated` → 200 with the provider's JSON (Test: `{"id","uuid"}` of its row).
On failure: response first, guard destructor rolls back **everything written inside the request**, including type 11 and any rows the provider wrote
on the same connection (nested guards are no-ops). The withdrawal stays at its previous status (normally 9) and can be approved again.
Provider-side writes (type 14/15, fee, payout ids) happen in provider classes — other slices; the amount/fee they pay out is read via
`getLatestWithdrawalApprovalAmounts(uuid)` = latest row of type 11 **or** 66 (WAL:11-31; used at FourBillPixPp.cpp:634, FourBillMercadoPagoPp.cpp:665,
InsideExPp.cpp:527, PayplayPp.cpp:501, PayplacePp.cpp:964).

### 2.8 `POST /private/withdrawal_approve` — V1 PRM approve (legacy)

Same preamble as V2 but: no `withdrawal_request_uuid` presence check (empty uuid → not found 400(9)); select without `LIMIT`; insert type 11 with **no fee**;
no `request_to_payment_provider` check (WA:1038-1122). Dispatch via `getWithdrawalParameters` (row only, `account = ""`) (WA:2502-2528) and supports only:
InterKassa (uses the **approver's** `X-Real-Ip`; additionally empty response → 500 "empty withdrawal response from payment provider") (WA:1128-1163),
Test (WA:1165-1188), InternalCrypto (**commits type 11 only and returns `{}` — no payout rows**, WA:1190-1195); others → `logic_error` 500 (WA:1197-1201).
No `notifyBalanceUpdated` in V1.

### 2.9 `POST /private/withdrawal_decline` — PRM decline (confiscation)

Request (SW:13553): `withdrawal_request_uuid`, `comment`. Steps (WA:2228-2308): lock mutex; latest rows by uuid (no limit) → 400(9); `isTransitionAllowed(12)` **before**
opening the guard and **without** `FOR UPDATE` (WA:2258-2264); funds = latest row; guard; `finalizeWithdrawalDecline` → type 12, reason `WithdrawalDeclineByPrm`,
response = plain comment → `pending -= amount` → commit → 200 `{"terminal":true}` → decline email (template `WithdrawalDecline`, data `{uuid, amount: funds.toString(), comment}`).

### 2.10 `POST /private/cancel_withdrawal` — PRM cancel (release)

Request (SW:13190): `withdrawal_request_uuid` (required), `comment`. Steps (WA:2399-2436): lock mutex; empty uuid → 400(9); original type-9 row id → 400(9) if none;
`cancelWithdrawalImpl(originalId, WithdrawalCancelledByPrm(29), WithdrawalCancelByPrm, comment)`; 200 empty body.

### 2.11 Provider withdrawal webhooks (handlers in WA; DB writes happen inside provider classes)

Common shape: call `pp.processWithdrawalWebhook(body, headers)`; empty result → 500 detailed `{"error":{"code":0,"description":"transaction is empty"}}`;
read `player_id`, `transaction_uuid`, `transaction_type` (string name) from the result; then **only** a push notification and 200 `{}`:

| Result `transaction_type` | Notify reason | Response |
| --- | --- | --- |
| `WithdrawalWebhookApprovedByPaymentProvider` | `WithdrawalApproveByPp` | 200 `{}` |
| `WithdrawalWebhookDeclinedByPaymentProvider` | `WithdrawalWebhookDeclineByPp` | 200 `{}` |
| `WithdrawalWebhookQueuedByPaymentProvider` | `WithdrawalWebhookQueueByPp` | 200 `{}` |
| `WithdrawalWebhookExpiredByPaymentProvider` (Payplace only) | `WithdrawalWebhookQueueByPp` | 200 `{}` |
| `DepositLinkExpired` | none | 200 `{}` |
| other | — | 400 code 0 "unknown transaction type: <int>, uuid: <uuid>" |

* 4bill (WA:1806-1925): `GET`, path param `:external_transaction_id` = **our** transaction uuid (empty → 400(0)); `SELECT payment_provider_id FROM transaction WHERE uuid=?` (no order;
  first row) → 400(0) if none; `FourBillFactory::makePaymentProvider(type, db)` → 400(0) "can't handle payment provider: X" if not a 4bill type; calls
  `processWithdrawalWebhook({"transaction_uuid": uuid}, headers)`. `pix` = result `pix`; `documentId` = result **`transaction_type`** (bug, WA:1847). Notifications carry pix/documentId (ignored by `notifyBalanceUpdated`, BC:3487-3488).
* InsideEx (WA:1927-2009): body must contain `data` (400(0) "missing main 'data' field") whose value is a **JSON string**, parsed and passed (WA:1935-1941).
* Payplay (WA:2011-2087): order-preserving body passed as is.
* Payplace (WA:2089-2226): header `x-signature` required (400(0) "Invalid Payplace header provided - no 'x-signature' is found"); service =
  `body.data.relationships["payout-service"].data.id`: `"payment_card_uah"` → PayplaceCard + `payments.payplace.card.payout.private_api_key`;
  `"mtb_uah"` → PayplaceIban + `payments.payplace.iban.payout.private_api_key`; other → 400(0) "Unimplemented or unprocessable Payplace service provided: X";
  `x-signature` must equal `PayplaceIbanPp::createPayplaceSignatureRaw(rawBody, key)` computed over the **raw body bytes** → else 400(0) "Signature check failed".
  On Approved, before notifying, publish `result["fiscal_request"]` to RabbitMQ queue `rabbitmq.fiscal_processor_service_requests_queue`; failure only logged CRITICAL (WA:2157-2170).

### 2.12 `POST /public/testpp/withdrawal_webhook` — fake provider callback (TP:454-611)

Body (all `at()`, missing/mistyped → 500 generic): `player_id` (uint), `internal_transaction_id` (uint), `withdrawal_request_uuid` (string),
`external_transaction_id` (string), `status` (uint: **0 approve, 1 decline, 2 queue** — `WithdrawalWebhookStatuses`, `api/engine/include/engine/api/WithdrawalWebhookStatuses.h:8-13`),
`funds` (`{money_type, currency, amount}`).
Guard opened, then per status: `isTransitionAllowed(16|17|21, uuid)` (400 code 10) → `updateBalance` with type 16/17/21, provider Test,
**`player_payment_method_id = 1` hard-coded**, uuid, `payment_provider_transaction_id = external_transaction_id`, request `""`, response = body,
reason `WithdrawalApproveByPp` (pay out: `pending -= funds`) / `WithdrawalWebhookDeclineByPp` (release: `available += funds, pending -= funds`) /
`WithdrawalWebhookQueueByPp` (none) → commit → **after commit** `savePaymentMethod(player, Test, body.dump())`. Other status → 400 `IncorrectWithdrawalWebhookStatus`(3).
200 empty. `player_id` and `funds` are taken from the body and never checked against the withdrawal.

---

## 3. Withdrawal state machine

Status = `type_id` of the latest row for the uuid (`TT:12-114`). Transition rules: `isTransitionAllowed(newType, uuid)` (WA:2859-2950) +
`isPrmFinalApprovalAllowedFromPrevious` (WA:300-330).

| Type (id) | Written by | Balance effect | Allowed only if latest is |
| --- | --- | --- | --- |
| `WithdrawalRequestedByPlayer` (9) | V1/V2 request | hold: avail −A, pending +A | always (WA:2895-2899) |
| `WithdrawalRequestedByPlayerFailed` (10) | V1/V2 request on limit failure; own new uuid | none | always |
| `WithdrawalApprovedByPrm` (11) | PRM approve V1/V2, risk APPROVED | none | `isPrmFinalApprovalAllowedFromPrevious`: 9 → yes; 66 → **no** (legacy guard); 18/19 → yes; 67/68 → yes iff latest `payment_provider_response` is **not** terminal (`terminal` true/1/"true"/"1", recursively unwrapping a one-element array or a JSON string up to depth 2, TRU:12-101); else no |
| `WithdrawalDeclinedByPrm` (12) | PRM decline, risk REJECTED | confiscate: pending −A | same rule as 11 |
| `WithdrawalCancelledByPrm` (29) | PRM cancel, risk CANCELLED | release: avail +A+fee+tax, pending −same | same rule as 11 |
| `WithdrawalCancelledByPlayer` (13) | player cancel | release | 9 (WA:2915-2919) |
| `WithdrawalApprovedByRiskManager` (66) / `Rejected…` (67) / `Cancelled…` (68) | **nobody now** (legacy rows only); reasons 90 none / 91 confiscate / 92 release | — | 9 (WA:2900-2906) |
| `WithdrawalRequestApprovedByPaymentProvider` (14) | provider pipelines (Internal, InternalCrypto, Test here; others in their slices) | none | 11 or 66 (WA:2920-2926) |
| `WithdrawalRequestDeclinedByPaymentProvider` (15) | provider pipelines; Test fail flags | release (InterKassa: +A only) | 11 or 66 |
| `WithdrawalWebhookQueuedByPaymentProvider` (21) | webhooks | none | 14 or 21 (WA:2927-2941) |
| `WithdrawalWebhookApprovedByPaymentProvider` (16) | webhooks; Internal/InternalCrypto immediately | pay out: pending −(A+fee+tax) | 14 or 21 |
| `WithdrawalWebhookDeclinedByPaymentProvider` (17) | webhooks | release | 14 or 21 |
| `WithdrawalRequestApprovalPeriodExpired` (22) | only the never-started Interkassa poller (IK:1592-1620) | (via IK `declineWithdrawalRequestByPp`) | 14 or 21 |
| `WithdrawalWebhookExpiredByPaymentProvider` (55) | Payplace slice | per Payplace slice | **not handled** by `isTransitionAllowed` → would throw 400 code 11 "incorrect new transaction type id" (WA:2943-2948) |
| `WithdrawalConversionToPaymentProviderCurrencyFailed` (18) / `…FromPaymentProviderCurrencyFailed` (19) | provider pipelines on FX failure (InternalPp tries, but rolled back, §5.1) | release | no check (not in switch → would throw if checked) |

Terminal states: 10, 12, 13, 16, 17, 29 (and 15 in practice). 66/67/68 are legacy intermediates.

Triggers and timing:

* **Player** creates (9/10) and may cancel only while latest = 9.
* **Risk Manager** (support bot) and **PRM/FinDir/Admin** (backoffice) both drive 9 → 11/12/29 (single lane, WA:264-268, WA:302-304). No two-step approval remains.
* **Provider pipeline** drives 11 → 14/15 synchronously inside the approve request; **provider webhooks** drive 14/21 → 16/17/21.
* **Timers/expiry: none run.** `InterkassaP2PPp::startCheckingWithdrawalStatuses` (IK:1324) is never called (only `stop…` at AA:471); its expiry uses
  `getInterkassaWithdrawalAllowedMillisecondsNumberToApproveTransaction` and declines only even-id Test rows (IK:1612). Views (§6) are only queues for humans.
* **Idempotency**: none for creation (every POST = new uuid). Repeated approve/decline/cancel → 400 code 10 (state moved). Duplicate provider approve callback → 400
  from the transition check (not 200); duplicate "queued" → accepted, new row each time. Test webhook and decline do the check without a row lock (§9).
* Cancel by user after approval is impossible (latest ≠ 9).

---

## 4. Risk and approval rules

### 4.1 `checkLimits(..., WithdrawalRequestByPlayer, delta, provider, gameType={}, externalId)` (BC:2782-2866)

Evaluated in this order; "critical" results return immediately, others are collected and the result with the **smallest corrected delta** wins
(first minimal). Callers reject the request when `corrected < requested` — partial withdrawals are never executed.

1. **Ludoman register** (`LudomanDatabase::checkIfTheUserExists`) (BC:3142-3178): `Ludoman` → **logs the player out** (`LogoutByPrmDueToLudoman`) and fails with 23;
   internal/external check failure → also logs out, codes 24/25. Corrected delta 0.
2. No provider → `FailedInternally`, code 5 (BC:2789-2794).
3. **PayplaceCard**: `externalId` must match regex `regex.mastercard_bin` (setting) → else code 29 (BC:2796-2806).
4. **Requisite match** (BC:3046-3140):
   * PayplaceCard: player must have a successful deposit in this money config → else 30 `WithdrawalNoDeposits`; if card given: prefix = first 6, suffix = last 4 chars;
     must match a non-archived KYC card mask (`kyc_aml_cards_data.card_mask` joined to `kyc_aml_card_status` with `archived_at IS NULL`) **and** a successful-deposit
     account (`PaymentProviderMysqlImpl::getSuccessfulDepositAccounts`, `cardMaskMatchesCardNumber`) → else 26 `WithdrawalCardNotMatchingDeposit`.
   * PayplaceIban: needs successful deposits (30); IBAN required (empty → 26); `getMaskIban(iban)` must match a KYC IBAN mask (`KycAmlMysqlImpl::findByIbanMask`) **or**
     any successful-deposit account via `ibanMaskMatchesIban` → else 26.
5. **Provider min/max** (BC:3364-3394): row `hints_per_currency_per_payment_provider(provider, currency)`; min = `withdrawal_steps[min(N, len-1)]` where N = number of
   the player's completed payouts (type 16) in that money config (PD:1175-1195); max = `max_withdrawal`. No row or NULL/empty steps → `FailedInternally` (critical, corrected 0, code 7).
   `delta < min` → critical (code 7); `delta > max` → corrected = max (code 7).
6. **Mandatory remainder** (only if the player ever received a sign-up bonus > 0 and `available >= delta`) (BC:3396-3440):
   `minWithdrawal` = provider min (above) if the player has any deposit sum > 0 in the base real-money currency, else setting `limits.global.withdrawal.minimum_w_bonus`;
   `remainder` = `limits.global.withdrawal.remainder`. `available < minWithdrawal + remainder` → critical, code 14; `delta > available - remainder` → corrected = `available - remainder`, code 14.
   (Early-return test mistakenly checks the provider result, BC:2831; outcome is the same via min selection.)
7. **Low balance** (BC:3211-3240): `available < delta` → corrected = available, code 8 (non-critical → rejected by the caller).
8. **Global withdrawal limits** (BC:3327-3362): for each configured window — daily 1 day, weekly 7 days, monthly **31** days, rolling from `now()` (ST:360-364):
   `total` = Σ `amount` of type-16 rows (completed payouts only) since `now - window` in this money config; any window with `limit - total <= 0` → critical code 6;
   otherwise corrected = smallest remaining (code 6) if it does not exceed delta.

V2 adds after the check: `withdrawalRequestByPlayer` throws (500) if `available < amount` at insert time (BC:1114-1122).

### 4.2 Approval-time rules

* Transition gate (§3). PRM/risk approve, decline and cancel are equivalent; the only differences are the stored response (envelope vs plain comment) and
  which actor field exists. No amount thresholds, no four-eyes, no per-actor authorisation (any holder of the service token can do everything).
* `X-Real-Ip` required on approve (risk APPROVED, PRM V1/V2) unless `ip_data.api_key` equals the placeholder `INVALID_IP_DATA_API_KEY` (WA:908, 1043, 1693).
* Payplace providers: KYC personal data must exist at approval (WA:1470-1475, 1522-1527).
* No re-check of limits, balance or KYC/AML card status at approval time (except what provider classes do).

### 4.3 Fees

* Request rows carry no fee (`fee`/`country_tax` default 0) (WA:780-794); the requested `amount` is gross ("the fee is included in delta amount", WA:743).
* Fee formula used by provider pipelines for withdrawals (`BasePp::calculateFee(db, funds, isDeposit=false, provider)`, BP:16-79):
  `fee = ceil(A − A / (1 + withdrawal_fee_ratio))` when ratio > 0, plus `withdrawal_fee_funds` (fixed, in minor units) **except for Payplay**
  (its network fee is already netted). Computed on minor units with `double`; always rounded up. Ratios/funds live in `payment_provider` (§6);
  current values per migrations: Internal 0.01 (M/V1.222) then **0** (M/V1.297:27); InterKassa 0.02 (M/V1.247:3); InternalCrypto ratio 0 + 100 fixed (M/V1.248:4-5).
* Fee/tax written on later rows are used when paying out (`WithdrawalApproveByPp` takes fee/tax from `TransactionParams`) and when releasing
  (`withdrawalCancel` takes them from `UpdateBalanceParams`). `cancelWithdrawalImpl` releases `amount + fee + country_tax` of the **original** row (WA:2355-2381).
* Country tax: `BasePp::calculateCountryTax` (BP:82-104), used by Payplace (other slice).

---

## 5. Internal providers

### 5.1 `InternalPp` — provider 7 "Internal" (`IPh:8-33`, `IP`)

An in-house "manual" provider: **no external HTTP call, no signature, no URL**. Approval marks the payout as completed immediately; the actual transfer
(UAH to a card) is done outside the system using the stored params.

* `getPaymentProvider()` → `Internal` (IP:18-21).
* `approveWithdrawalByPrm(params, txInfo)` (IP:23-151), called inside the approve request's open transaction:
  1. Card = `params.cardNumber` with spaces removed (IP:33-34).
  2. Provider currencies = `currency_id`s of `hints_per_currency_per_payment_provider` rows for provider 7; empty → `InternalErrorException(3 FundsInvalidCurrency, "failed to determine payment provider currencies")`;
     must contain **UAH (hard-coded)** → else `InternalErrorException(3, "no payment provider currency match for player's withdraw currency")` (IP:71-82).
  3. Convert `funds` (must be in the base real-money currency, else conversion fails) to UAH via `ExchangeCalculator::fromBaseCurToPaymentCur` (IP:84;
     `ExchangeCalculator.cpp:183-194`). On failure: lambda writes type 18 `WithdrawalConversionToPaymentProviderCurrencyFailed`, reason
     `WithdrawalCurrencyToPpCurrencyConversionFail` (would release funds) under a **nested, no-op** guard, then throws
     `InternalErrorException(16, <json>, {"error":{"code":2,"description":"to payment currency funds: …"}})` → outer rollback removes that row too (IP:36-69, 85-90).
  4. Params map: `amount = to_string(convertedUAH / 100)` (integer division → whole hryvnias, kopecks dropped), `currency = "UAH"`, `paymentNo = uuid`,
     `details[card] = card`, `method = "card"` (IP:92-96).
  5. Insert type 14 `WithdrawalRequestApprovedByPaymentProvider`, reason `WithdrawalRequestApproveByPp` (no balance change), method, uuid, request = `json_t{params}.dump()`
     (nlohmann brace-init of one element → serialised as a one-element array `[{...}]`), response `""` (IP:98-118).
  6. Insert type 16 `WithdrawalWebhookApprovedByPaymentProvider`, reason `WithdrawalApproveByPp` → **pay out** `pending -= A` (no fee) (IP:120-139). Amount `A` is the original
     request amount in the player's currency (not the converted one).
  7. Return `{"id": <type-16 row id>, "uuid": uuid}` (IP:141). Any exception → `InternalErrorException(0, what)` (IP:143-150).
* `requestDeposit` (IP:158-222): latest row of the uuid must be `DepositRequestedByPlayer` (else 400 `IncorrectPreviousTransactionTypeId`), writes `DepositLinkGeneratedByPaymentProvider`
  (reason `DepositLinkGenerationByPp`), commits, returns `{"transaction_id","transaction_uuid"}`.
* `processDepositWebhook(body)` (IP:224-332) — behind unauthenticated `POST /public/internal/deposit_webhook` (AA:1145): body `transaction_uuid`; latest row must be
  `DepositLinkGeneratedByPaymentProvider`; funds = `RealMoney` + row currency + row amount; deposit promo processed **before** the guard (IP:298); payment method
  find-or-insert with `data = ""` (IP:265-302); writes `DepositWebhookApprovedByPaymentProvider` (reason `DepositApproveByPp`, response = body); returns
  `{"transaction_type","player_id","transaction_uuid","delta": amount+promo, "deposit_bonus_delta": funds}`.
* `approveDepositByPrm`, `processWithdrawalWebhook`, `requestWithdrawal` → return `{}` (IP:153-156, 334-344).
* `isTrueDepositStatusOrder` (IP:346-359): Requested → always; LinkGenerated ← Requested; WebhookApproved ← LinkGenerated; else false.

### 5.2 `InternalCryptoPp` — provider 12 "InternalCrypto" (`ICPh:8-33`, `ICP`)

Manual crypto payout, **no external calls**. Provider is `active = false, archived_at = now()` since M/V1.297:26 (but the code paths are still reachable).

* `approveWithdrawalByPrm` (ICP:21-98): card with spaces removed — computed and unused (ICP:28-29); hints currencies for provider 12 must be non-empty and contain the
  **base real-money currency** (setting `payments.general.real_money_currency`), else `InternalErrorException(3, …)` (ICP:31-42). No conversion.
  Insert type 14 (reason `WithdrawalRequestApproveByPp`, `cryptoWallet` passed but not persisted, response `""`), then type 16 (reason `WithdrawalApproveByPp` → pending −A)
  (ICP:44-86). Returns `{"id","uuid"}` of the type-16 row.
* `requestDeposit` returns `{"transaction_id","transaction_uuid"}` without writing anything (ICP:105-112); other methods return `{}`; `isTrueDepositStatusOrder` always false (ICP:131-134).

### 5.3 Shared interface

Both implement `IPaymentProvider` (`api/include/api/endpoints/deposit/IPaymentProvider.h`): `getPaymentProvider`, `requestDeposit`, `processDepositWebhook`,
`requestWithdrawal`, `approveWithdrawalByPrm`, `approveDepositByPrm`, `processWithdrawalWebhook`. Each creates its own `BalanceController` on the injected connection
(IP:27-28, ICP:25-26).

---

## 6. `TestsPaymentProviderAPI` — fake provider 6 "Test" (`TP`)

Simulates a payment provider entirely in-process for API tests **and** for funding bot accounts at sign-up in every environment (`SignUpAPI.cpp:2145-2166` calls
`requestDepositImpl` with `payment_provider_id = Test` and then `processTestPaymentProviderDepositWebhookImpl` with status approve). Routes are registered unconditionally.

* `prepareTestsPaymentProviderDeposit(body)` (TP:41-142), called from `POST /public/deposit` for provider 6 (DepositAPI.cpp:497-501): body flags
  `fail_funds_conversion` → `DepositLinkGenerationByPaymentProviderFailed` + `{"error":{"code":16,"description":"failed to convert funds: …"}}`;
  `fail_deposit_preparation` → same type + code 4 "failed due to fail_deposit_preparation flag"; else `DepositLinkGeneratedByPaymentProvider` and
  `{"url":"https://pokercasta.com","transaction_id","transaction_uuid"}`. Each in its own (possibly nested) guard with commit.
* `prepareTestsPaymentProviderWithdrawal(request, writer, bc, body, player, {funds, provider}, txInfo, commitImmediately)` (TP:144-253) — the "payout call":
  `fail_funds_conversion` → write type 15 (`WithdrawalRequestDeclineByPp`, release) with response "failed to convert funds: <funds>", then throw
  `InternalErrorException(16, …)`; `fail_withdrawal_preparation` → type 15 + `InternalErrorException(2, "test payment provider responded: failed due to fail_withdrawal_preparation flag")`;
  else type 14 (`WithdrawalRequestApproveByPp`) with response "test payment provider: withdrawal preparation successful" and return its `{id, uuid}`.
  On exception it **writes the HTTP response itself** (500 detailed / 400 / 500) and returns `{}`. Both callers pass `commitImmediately=false`, so on failure the
  caller returns without committing and the type-15 row (and type 11) are rolled back.
* `POST /public/testpp/deposit_webhook` (TP:255-452): body `internal_transaction_id`, `account`, `amount`, `money_type`, `currency`, `status` (**1 approve, 2 decline, 3 queue**,
  `DepositWebhookStatuses`); row looked up by id (else 400 code 12). Approve: transition check, `savePaymentMethod(player, Test, {"account": account})`, write
  `DepositWebhookApprovedByPaymentProvider` (reason `DepositApproveByPp`, external id = the internal id as string, response = body) with **amount from the body**,
  notify. Decline/queue analogous (payment method data = whole body). Other status → 400 code 13.
* `POST /public/testpp/withdrawal_webhook` — §2.12.
* `POST /private/payment_providers_info` (TP:613-653): returns `{"payment_providers_info":[{id, name, currency, min_deposit, max_deposit, default_deposit, withdrawal_steps,
  max_withdrawal, default_withdrawal, logo, exposure_rule_applies, active}]}` for providers with `exposure_rule_applies = 1` joined to their hints rows (BS:321-355).

---

## 7. Database objects touched (current schema, `DB`)

### `transaction` (DB:3919-3957)
`id int unsigned PK AI`, `player_id int unsigned NOT NULL FK player`, `type_id int unsigned NOT NULL FK transaction_type`, `resolution_id tinyint unsigned NULL FK payment_resolution`
(M/V1.341), `money_type_id int unsigned NOT NULL FK money_type`, `currency_id int unsigned NOT NULL FK currency`, `amount int NOT NULL`, `fee int NOT NULL DEFAULT 0`,
`country_tax int NOT NULL DEFAULT 0`, `player_payment_method_id int unsigned NULL` (FK dropped by M/V1.351), `payment_provider_id int unsigned NOT NULL FK payment_provider`,
`payment_provider_transaction_id varchar(255) NULL`, `request_to_payment_provider text NULL`, `payment_provider_response text NULL`,
`created_at timestamp NOT NULL DEFAULT CURRENT_TIMESTAMP`, `uuid varchar(36) NOT NULL`, `fiscal_receipt_id varchar(36) NULL`, `commentary varchar(512) NULL`.
Indexes: `uuid`, `(uuid,type_id)`, `(uuid,type_id,created_at)`, per-FK keys, `fiscal_receipt_id`. Note `amount`/`fee` are 32-bit signed although code uses int64.
Usage in withdrawal: every state row; `request_to_payment_provider` of the type-9 row = request JSON (V2: body + `X-Real-Ip` + resolved `iban`/`card_number`);
`payment_provider_response` = error text / comment / review envelope / provider payload.

### `balance` (DB:105-115)
PK `(player_id, money_type, currency)`; `available int NOT NULL DEFAULT 0`, `in_play int`, `in_waitlist int`, `pending_withdrawal int NULL DEFAULT 0` (M/V1.010).

### `balance_audit` (DB:124-150)
`id`, `player_id`, `money_type`, `currency`, `waitlist_entry_id`, `table_id`, `hand_id`, `transaction_id`, `reason int unsigned FK update_balance_reason`, `balance_delta`,
`in_play_delta`, `reserved_delta`, `pending_withdrawal_delta int NULL DEFAULT 0` (M/V1.010), `code int unsigned DEFAULT 1`, `available`, `in_play`, `in_waitlist`,
`created_at`, `external_id char(50) UNIQUE`. One row per balance-moving withdrawal op (BC:1150-1162 etc.).

### `player_payment_method` (DB:2109-2125)
`id`, `player_id FK`, `payment_provider_id FK`, `data varchar(1024) NOT NULL` (JSON like `{"account":"…"}` for legacy rows, `''` for newer ones; M/V1.099),
`payment_account varchar(255) NOT NULL DEFAULT ''` (full requisite or `prefix+suffix` mask; M/V1.351), `payment_method_status_id int unsigned NOT NULL DEFAULT 1 FK`,
`created_at`, `updated_at`. `UNIQUE(player_id, payment_provider_id, payment_account)` (M/V1.351 replaced the old unique on `data`).

### `payment_provider` (DB:1703-1719)
`id`, `name varchar(36)`, `currency int unsigned` (provider's target currency), `deposit_fee_ratio double NULL`, `deposit_fee_funds int DEFAULT 0`,
`withdrawal_fee_ratio double NULL` (M/V1.222), `withdrawal_fee_funds int NOT NULL DEFAULT 0` (M/V1.248, M/V1.269), `logo`, `exposure_rule_applies tinyint DEFAULT 1`,
`active tinyint DEFAULT 1`, `created_at`, `updated_at`, `archived_at`. Withdrawal code does **not** check `active`/`archived_at`.

### `hints_per_currency_per_payment_provider` (DB:1123-1138; M/V1.211, M/V1.245)
PK `(currency_id, payment_provider_id)`; `min_deposit`, `max_deposit`, `default_deposit`, `deposit_hints json`, `withdrawal_steps json NULL` (array of minimum withdrawal
per completed-payout count; replaced `min_withdrawal` in M/V1.245), `max_withdrawal int`, `default_withdrawal int`, `withdrawal_hints json` (UI presets).
Also the source of "which currencies a provider supports" (`ExchangeCalculator::getPaymentProviderCurrencies`, `ExchangeCalculator.cpp:201-213`).
Withdrawal-relevant data migrations: M/V1.139 (hints), M/V1.247 (InterKassa USD steps `[2000]`, max 50000), M/V1.248 (InternalCrypto USD steps `[600]`, max 50000),
M/V1.250, M/V1.261 (providers 12/13 USD steps `[500,1000,2000]`), M/V1.297 (Payplay), M/V1.317/V1.318 (Payplace UAH steps `[10000]`, max 2999900).

### `transaction_type`, `update_balance_reason` (DB:3965-3983)
Lookup tables `(id, name)`. Withdrawal rows: transaction types 9-19, 21, 22 (M/V1.099), 29, 55 (M/V1.326), 66-68 (M/V1.342); reasons 90-92 (M/V1.342).
Historic migrations renumbered ids in place (M/V1.010, M/V1.042) — ids are significant, keep them.

### `payment_resolution` (DB:1765-1769; M/V1.341)
`(id tinyint, name)`, 0 Invalid … 35 Ok. Written into `transaction.resolution_id` only when a provider supplies a resolution (BC:833-836); withdrawal handlers in this slice never set it.

### `email`, `email_per_player_link` (DB:796-848)
Read by `getWithdrawalParametersV2` for `params.email` (WA:2537-2543): `email.name` where both `archived_at IS NULL`.

### `kyc_aml_card_status`, `kyc_aml_cards_data` (DB:1182-1212)
`kyc_aml_card_status(id, player_id, status_id, verification_id UNIQUE, created_at, updated_at, archived_at)`;
`kyc_aml_cards_data(card_ver_id PK FK→status.id, card_mask varchar(11) NOT NULL, iban_mask varchar(30) NULL, created_at)`. Read by the requisite check (§4.1).

### Views (DB:5175-5205; not read by account_service code — consumed by bots/BI)
* `v_withdrawal_requests` (M/V1.342, replaced `withdrawal_requests` from M/V1.106): latest row per uuid (`MAX(id) GROUP BY uuid`) where `type_id = 9`; columns
  `id, uuid, player_id, type_id, money_type_id, currency_id, amount, payment_provider_id, payment_provider_response` — the Risk Manager queue.
* `v_withdrawal_requests_waiting_for_findir` (M/V1.345): same columns; latest row is type 66, or type 67/68 whose `payment_provider_response.terminal` (directly or inside a
  JSON-encoded string) is not `true`/`1`. With the converged lane this queue only holds legacy rows.

### Other reads
`player_payment_method ⋈ transaction` (mandatory methods, hints), `player` / sessions (logout on Ludoman), KYC personal data (`KycAidClient`), deposit sums and sign-up
bonuses (`PlayerData`), `traffic` (fft additional data in the observer event, BC:864-868).

---

## 8. Settings keys (meaning only)

| Key (`ST` line) | Meaning |
| --- | --- |
| `api.auth_token` (ST:340) | shared service token for every `/private/*` route |
| `ip_data.api_key` (ST:716) | if equal to placeholder `INVALID_IP_DATA_API_KEY`, `X-Real-Ip` is not required on approvals |
| `limits.global.withdrawal.daily / weekly / monthly` (ST:360-364) | rolling global payout caps over 1 / 7 / 31 days |
| `limits.global.withdrawal.remainder` (ST:365) | balance that must remain after a withdrawal for bonus recipients |
| `limits.global.withdrawal.minimum_w_bonus` (ST:366) | minimum withdrawal for bonus recipients without deposits |
| `regex.mastercard_bin` (ST:244) | regex the PayplaceCard payout card must match |
| `payments.general.real_money_currency` (ST:440) | base real-money currency (InternalCrypto support check, FX base, remainder rule) |
| `payments.payplace.card.payout.private_api_key`, `payments.payplace.iban.payout.private_api_key` (ST:605, ST:615) | Payplace webhook signature keys (secret) |
| `rabbitmq.fiscal_processor_service_requests_queue` (ST:322) | queue for fiscal receipts on Payplace payout approval |
| `rabbitmq.withdrawal_requested_routing_key` (ST:326) | routing key of the `WithdrawalRequested` outbox event |
| `email_messaging.email_from` (ST:262), `email_templates` (ST:254-255) | sender and localized template ids (`WithdrawalDecline` used; Request/Success/ServiceError/Cancellation defined but unused) |
| Interkassa withdrawal poller settings (`getInterkassaWithdrawalAllowedMillisecondsNumberToApproveTransaction`, `getInterkassaWithdrawalsRefreshThreadsCount`, IK:1166, IK:1181) | only for the never-started expiry poller |

---

## 9. Nuances (easy to lose in a port)

1. Status is "latest row by id for the uuid", of **any** type, including non-withdrawal types (WA:2864; BS:374-382). Player cancel pre-filters by withdrawal types (WA:2462) but the impl re-checks unfiltered.
2. The request `amount` is gross; fees appear only on provider rows; request rows store `fee = 0`.
3. **Decline = confiscation** (pending −A, available unchanged); **cancel = refund to available**. Risk REJECTED is a decline; risk CANCELLED is a cancel.
4. Decline uses the **latest** row's amount; cancel uses the **original** request row's amount + fee + country_tax (WA:2266-2268 vs WA:2355-2360).
5. Approve rows copy `fee` from the latest row in V2/risk (WA:944, 1759) but not in V1 (WA:1098).
6. PRM V2 stores the plain comment in `payment_provider_response`; risk review stores the JSON envelope with `terminal: true`. The FinDir view and the PRM gate parse `terminal` from there.
7. Provider payouts receive the **player's** request-time IP (`requestToPp["X-Real-Ip"]`), except V1 InterKassa which uses the approver's IP (WA:1146 vs WA:1269).
8. V2 persists the resolved `iban`/`card_number` into the request JSON because the payout re-reads only that JSON (WA:731-734); `params.account` is the IBAN.
9. `payment_method_id` rows whose `payment_account` contains `'+'` are masks and cannot be used for payout (WA:683-689).
10. Only `PayplaceIban` uses the IBAN requisite (`usesIbanRequisite`); only `Internal` requires `card_number` at request time.
11. Payplace payouts substitute KYC `full_name` and `document_id` for card holder / document (WA:1484, 1488, 1536, 1540).
12. Notify reasons differ per provider after approval: InterKassa/Test → `WithdrawalApproveByPp`, 4bill/InsideEx/Payplay/Payplace → `WithdrawalRequestApproveByPp`,
    Internal/InternalCrypto → `WithdrawalApproveByPrm` (clients key UI on `reason`).
13. Payplace "expired" webhook is reported to the client as `WithdrawalWebhookQueueByPp` (WA:2185-2192). `DepositLinkExpired` from a withdrawal webhook is silently 200.
14. Payplace signature is computed over the raw body before JSON parsing (byte order matters) (WA:2095, 2127); service ids `payment_card_uah` / `mtb_uah`.
15. 4bill webhook is a `GET` whose path parameter is our uuid; the provider class fetches the real status (poll-after-notify).
16. Webhook status integers differ between deposit (1/2/3) and withdrawal (0/1/2) test webhooks.
17. Internal provider: hard-coded UAH, amount sent in whole hryvnias (`/100`, truncated), payout considered completed at approval. InternalCrypto: base currency, completed at approval.
18. `X-Real-Ip` requirement is toggled by a magic setting value `INVALID_IP_DATA_API_KEY`.
19. Global limits count completed payouts only (type 16) over rolling 1/7/31-day windows computed from the app clock (`system_clock::now()`) against MySQL `TIMESTAMP`
    columns; no session `time_zone` is set (`api/src/api/storage/SqlStorage.cpp:59,81`), so window boundaries depend on the DB server's time zone.
20. Minimum withdrawal escalates with the number of completed payouts (`withdrawal_steps[N]`, capped at the last element).
21. A Ludoman hit during any withdrawal limit check (including the read-only hints endpoint) **logs the player out**.
22. The Test provider is production code: bots are funded through it at sign-up.
23. `InterkassaP2PPp::startCheckingWithdrawalStatuses` would expire InterKassa rows and **only even-id** Test rows (IK:1612) — dead today but present.
24. Error codes are integers from three different enums; clients may depend on the exact integers (e.g. V1 zero amount = 6, IBAN missing = 15, X-Real-Ip = 24, invalid transition = 10).
25. Response bodies: success with no payload is an empty body with `Content-Type: application/json`; terminal decline/cancel by risk returns `{"terminal":true}`, PRM cancel returns empty.
26. Every money row also emits a durable outbox event; push notifications are in-memory and lost on restart (NS:19-33).

---

## 10. Bugs and smells

Severity: **C** critical (money/security), **H** high, **M** medium, **L** low.

1. **C — Unauthenticated fake-provider withdrawal webhook mints money.** `POST /public/testpp/withdrawal_webhook` has no auth (AA:1172) and takes `player_id` and `funds` from the
   body without checking them against the uuid's owner or amount (TP:461-466). A player whose own withdrawal sits at type 14/21 (any provider, after approval) can post
   `status=1` with their `player_id` and any `funds`: `withdrawalCancel` credits `available += funds`, `pending -= funds` with no lower bound (TP:513-541; BC:1258-1313; BS:570-573).
2. **C — Unauthenticated fake-provider deposit webhook credits body-supplied amounts.** `POST /public/testpp/deposit_webhook` (AA:1142) credits `amount` from the body (TP:284-288, 321-340)
   for any Test deposit at `DepositLinkGenerated`; a player can create one via `POST /public/deposit` with `payment_provider_id = 6` (DepositAPI.cpp:497-501) unless config blocks it (no
   `active` check visible).
3. **C — Unauthenticated Internal deposit approval.** `POST /public/internal/deposit_webhook` (AA:1145) approves any Internal deposit at `DepositLinkGenerated` with only the uuid (IP:224-332);
   no signature, no operator identity.
4. **H — Double credit after conversion failure / legacy risk outcomes.** PRM approve/decline/cancel are allowed after types 18/19 and non-terminal 67/68 (WA:317-327), but those rows already
   released (18/19/68: `withdrawalCancel`) or confiscated (67) pending funds (BC:300-316). A following PRM cancel releases the amount a second time (available +A again, pending negative);
   a following approve pays out from a pending balance that no longer holds the money (BC:1325-1336 throws, or consumes another withdrawal's pending).
5. **H — V1 request commits inside the loop** (WA:573-606): after the first `commit()` the connection is outside a transaction; the next entry's balance update autocommits and its
   `commit()` throws "Cannot commit a finished or failed transaction" → 500 although the withdrawal was persisted and money held; client retries create more withdrawals.
6. **H — Balance check without locking.** `getBalance` is a plain `SELECT` (BS:100-115), the V2 request path does not hold any mutex, and the update is `available += -x` (BS:557)
   → two concurrent requests can both pass `available >= amount` (BC:1114) and drive `available` negative. `m_TransactionMutex` is process-local (WA:348) so multi-instance deployments are unserialised anyway.
7. **H — Decline checks the transition outside the transaction and without `FOR UPDATE`** (WA:2258-2270), unlike approve/cancel; a concurrent approve/cancel on another instance can be followed by a decline.
8. **H — Test webhook race and wrong FK.** No mutex/row lock around check-then-insert (TP:468-503) → duplicate approve callbacks can both pay out; `player_payment_method_id = 1` hard-coded
   (TP:489, 528, 567) points at another player's method; `savePaymentMethod(body.dump())` runs after commit, outside the transaction, creating a new method row per callback (TP:505-506, 544-545, 583-584).
9. **H — Commit-then-throw yields 500 after success.** `notifyBalanceUpdated` (which throws if the player has no balances, BC:3494; `formAllBalancesJson`) runs after commit and before the
   200 in V2 request (WA:798-811) and in every approval branch (e.g. WA:1276-1289); the client sees 500 and a retry hits 400 code 10.
10. **H — Provider failure rollback hides partial external effects.** `finalizeWithdrawalApproval` rolls back all local rows when a provider returns `error` (WA:1270-1274 etc.); if the provider
    actually accepted the payout (timeout, ambiguous error), there is no local record of the attempt and the withdrawal can be approved again → double payout risk.
11. **M — Internal provider conversion-failure row is never stored**: the "inner" guard is a no-op, the row is rolled back with the outer transaction (IP:40-63; TG:4-11).
12. **M — Internal payout amount truncation**: `getAmount() / 100` drops kopecks (IP:92); request JSON stored as a one-element array due to `json_t{ params }` (IP:108).
13. **M — 4bill webhook `documentId` reads `transaction_type`** (WA:1847). FourBillPix payout passes `m_DocumentId` as `pix` (WA:1306, "TODO: better handling").
14. **M — `actor_tg_id` must be a string**: a numeric value throws `type_error` → 500 (WA:835); the same applies to non-string `withdrawal_request_uuid`/`comment` in approve/decline (WA:1048-1049, 1708, 2232-2233).
15. **M — V1 approve of InternalCrypto commits type 11 and stops** (WA:1190-1195): no payout rows, funds stay in pending forever unless cancelled.
16. **M — V1 notification uuid is always empty** (outer `transactionInfo` shadowed, WA:519, 583, 608-609).
17. **M — Mandatory-methods code breaks on non-JSON `player_payment_method.data`**: `json_t::parse(data).at("account")` (WA:505-506, 2711-2712, 2737-2738) throws for rows with `data = ''`
    (written by `InternalPp::processDepositWebhook`, IP:302, and by M/V1.351) → V1 request and hints return 500 for such players. Query has no `ORDER BY` although the FIFO logic depends on order (WA:2614-2620).
18. **M — Hints optional methods**: no money-type/currency filter and one entry per deposit transaction (duplicates) (WA:2731-2739). Swagger describes `cleared_withdrawal_methods` as an object keyed by provider; code returns an array (SW:13683-13703 vs WA:2775-2777).
19. **M — Requisite check underflow**: `paymentAccount.substr(size()-4)` throws `out_of_range` for card strings shorter than 4 chars → 500 (BC:3062-3063); V2 does not validate card length/format.
20. **M — Global limit ignores in-flight withdrawals** (only type 16 counted, BC:3333-3335; WA:2590-2596): many concurrent requests can exceed daily/weekly/monthly caps.
21. **M — PII/PCI exposure**: full PAN/IBAN persisted in `request_to_payment_provider` (WA:729-734, 592); every 400/500 logs the full request body (RU:13, 27, 39); IBAN logged at DEBUG (BC:3099);
    401 responses echo the supplied `X-Auth-Token` (AA:112, 117).
22. **M — `*balance` dereferenced without check** (WA:524, 717, 2756, 2820) when the player has no balance row for that money config → UB.
23. **M — Payplace webhook**: `result[fiscal_request]` on a `const json` with a missing key is UB (WA:2159); signature compared with non-constant-time `!=` (WA:2129); fiscal push is fire-and-forget
    before notification (WA:2160-2170); leftover `(void)privateApiKey;` (WA:2133).
24. **M — `WithdrawalWebhookExpiredByPaymentProvider` and conversion-failure types are not in `isTransitionAllowed`** → asking for them throws 400 code 11 (WA:2943-2948).
25. **L — Error-code collisions and naming**: V1 uses `DepositErrorCode` 5/6 (WA:436, 442), V2 IBAN uses `DepositErrorCode::InvalidCardNumber`=15 (WA:708), transitions use 10, X-Real-Ip uses SignUp 24 —
    all collide with different `WithdrawalErrorCode` meanings; `toString` lacks 10-13 and 22 and misnames 16 (WECc:24-52, 37); V2 approve uses `WithdrawalPreparationFailed` for a missing uuid (WA:1705).
26. **L — `payment_provider_id` truncated to 8 bits** before validation (WA:439, 650; `PP:41`). `money_type` not restricted to RealMoney on V2 (WA:638-648).
27. **L — Swagger drift**: V2 `card_number` marked required (SW:13147-13181) but only Internal needs it; approve `comment` required in swagger but optional in code; risk-review APPROVED response described as
    `{id, uuid}` while it is the provider's response (SW:13516-13531).
28. **L — `WithdrawalInfoV2::operator==` compares `m_Pix`/`m_DocumentId` twice and ignores `m_DepositId`, `m_Email`, `m_CbuCvu`** (WA:384-390).
29. **L — `getWithdrawalParametersV2` parses the same JSON eight times and throws on NULL `request_to_payment_provider`** (WA:2553-2561); with several active emails the chosen one is arbitrary (WA:2539-2545).
30. **L — Decline email thread** detached with `this` captured; all `send*Email` helpers except decline are dead (WA:2957-3099); `getWithdrawalInfo` dead (WA:2660-2678); `generateUuid()` unused (WA:425, 636);
    `BalanceController::withdrawalApproveByPrm` unreachable (BC:1167-1204); `RequestPaymentProviderErrorCode` unused; Interkassa expiry poller never started (IK:1324).
31. **L — Deposit promo before the guard** in `InternalPp::processDepositWebhook` (IP:298 vs IP:300): promo side effects are not rolled back if the approval fails.
32. **L — Personal fields not persisted**: `card_holder_name`, `phone_number`, `crypto_wallet`, `pix`, `document_id` exist only in the request JSON and the observer event (BC:792-843); `notifyBalanceUpdated`
    silently drops `pix`/`documentId` (BC:3487-3488, 3512-3531).
33. **L — `TT:28` comment says decline moves pending to available**; the code confiscates (BC:1206-1256). The comment is wrong or the code is; confirm with the owner before porting.
