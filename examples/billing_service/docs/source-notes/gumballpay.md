# GumBallPay (`GumBallPayPp`) — source notes

Source of truth: `services/account_service` at branch `feature/double-entry-ledger` (HEAD `b43f483e4`).
Paths below are relative to `services/account_service/`. Short names used in citations:

| Short name | Path |
|---|---|
| `GumBallPayPp.h` | `api/include/api/endpoints/deposit/GumBallPayPp.h` |
| `GumBallPayPp.cpp` | `api/src/api/endpoints/deposit/GumBallPayPp.cpp` |
| `DepositAPI.cpp` | `api/src/api/endpoints/deposit/DepositAPI.cpp` |
| `AccountAPI.cpp` | `api/src/api/AccountAPI.cpp` |
| `BalanceController.cpp` | `api/src/api/endpoints/balance/BalanceController.cpp` |
| `ExchangeCalculator.cpp` | `api/src/api/endpoints/deposit/ExchangeCalculator.cpp` |
| `PlayerData.cpp` | `api/src/api/endpoints/admin/PlayerData.cpp` |
| `Utils.cpp` | `api/src/api/utils/Utils.cpp` |
| `Settings.cpp` | `api/src/api/Settings.cpp` |
| `config.template` | `api/config/config.local.template` |
| `defaults.py` | `scripts/set_default_env_variables.py` |

Summary: GumBallPay runs on the **PaynetEasy-style "Paynet API v2"** (`/paynet/api/v2/...`, `control` =
SHA-1 checksum, responses as `key=value&...`). Card deposits through a hosted **sale form**. There
is **no webhook**: completion was meant to come from a background **status poller**, which is **never
started** (its call was commented out and later removed). So today a GumBallPay deposit creates a
link and is never completed or expired. The provider is archived (`V1.177`), but the deposit path
does not check that. A GumBallPay-specific endpoint `/public/validate_card` emails card masks for
whitelisting.

---

## 1. Identity

| Item | Value | Where |
|---|---|---|
| Enum | `engine::api::PaymentProvider::GumBallPay = 8` | `api/engine/include/engine/api/PaymentProvider.h:19` |
| Name string | `"GumBallPay"` | `api/engine/src/PaymentProvider.cpp:32,62` |
| `payment_provider.id` | `8`, `'GumBallPay'`, `currency = 3` (USD) | `api/migrations/V1.134__insert_gum_ball_pay_payment_provider.sql:1-2` |
| Payment method | bank cards (Visa/Mastercard) on the GumBallPay sale form; optional saved-card reference `cardrefid` | `GumBallPayPp.cpp:173-181` |
| Currencies | Amount is computed in the **base real-money currency** (`GumBallPayPp.cpp:116`; hints only have USD), but the `currency` field sent is a **separate setting** (`payments.gum_ball_pay.currency`, default `EUR`, `defaults.py:84`) — see Bugs #3. Status responses carry a 3-letter code parsed with `CurrencyTools::fromString` (`GumBallPayPp.cpp:556`). | |
| Deposit | Yes (link creation live; completion only via the disabled poller) | `GumBallPayPp.cpp:57-257`, `518-816` |
| Withdrawal | No. `requestWithdrawal`, `processWithdrawalWebhook`, `processDepositWebhook`, `approveWithdrawalByPrm`, `approveDepositByPrm` all return `{}` (`GumBallPayPp.cpp:45-53`, `259-267`, `511-516`). The hints table still has withdrawal limits for pp 8. | |
| QA player source | `player_source_type(5, 'GumBallPayQA')` | `V1.149__correct_db_for_play_money.sql:121`; enum `PlayerSource::GumBallPayQA` (`api/include/api/endpoints/admin/PlayerSource.h:17`) |
| Transaction type added | `28 DepositLinkExpired`, update_balance_reason `55 DepositLinkExpired` | `V1.134…sql:4-5` |

### Migrations

| Migration | Effect |
|---|---|
| `V1.134__insert_gum_ball_pay_payment_provider.sql` | Provider 8 (USD): deposit 500–79000, default 1000, hints `[500,1000,2500,5000]`; withdrawal 500–39000, default 5000, hints `[5000,10000,25000,50000]`; type 28 and reason 55; creates `card_masks(player_id, mask varchar(11), card_ref_id varchar(32))`, PK `(player_id, mask)`. |
| `V1.136__add_created_at_column_to_card_masks_table.sql` | `card_masks.created_at`. |
| `V1.140__add_payment_provider_id_to_card_masks_table.sql` | `card_masks.payment_provider_id` (FK), back-fills real GumBallPay `card_ref_id`s for listed players (`:16-58`), sets all to pp 8 (`:62-63`); deposit hints `[100,500,1000,2500,5000]`, min 100 (`:65-71`). |
| `V1.149__correct_db_for_play_money.sql:121` | player source 5 `GumBallPayQA`. |
| `V1.177__turn_off_gamballpay.sql` | `archived_at = NOW()` for id 8 (`active` left as is). |
| `V1.211__create_hints_per_currency_per_payment_provider_table.sql:31` | Hints row `(USD, 8)`: deposit 100–50000, default 100, hints `[100,200,500,1000,2000,5000]`; withdrawal 500–39000, default 500, hints `[500,1000,2500,5000,10000]`. |
| `V1.245__add_casta_pay_payment_provider_and_new_currencies.sql:31` | `withdrawal_steps = '[500]'` for `(USD, 8)`. |
| `V1.327__rename_card_masks_to_kyc_aml_cards.sql:9-33` | **Drops `card_masks`** (with all GumBallPay `card_ref_id`s) and creates `kyc_aml_card_status` / `kyc_aml_cards_data`; the code now reads `kyc_aml_card_status.verification_id` as the card ref (Bugs #6). |

---

## 2. Outgoing calls

All three operations use the swagger-codegen cpprest `ApiClient::callApi` with form parameters and
content type `multipart/form-data` (`GumBallPayPp.cpp:190-199`, `314-323`, `447-456`). Per the
swagger-codegen cpprest template this sends a `multipart/form-data` body with one part per field
(the generated client is not committed, so this is from the template, not checked against build
output). TLS validation is **on** (default `ApiConfiguration`; unlike the other providers). Timeout:
cpprestsdk default (30 s); blocking `.get()`; no retries.

URLs come from settings built in `config.template:330-332`:
`https://{POKERCASTA_GUMBALLPAY_URL}/paynet/api/v2/{sale-form|status|create-card-ref}/group/{GUMBALLPAY_ENDPOINT_GROUP_ID}`
(default host `sandbox.gumballpay.com`, `defaults.py:87`).

All `control` checksums: `SHA1Encrypt(str)` = SHA-1, **lowercase hex**, 40 chars (`Utils.cpp:46-58`).

All responses are parsed by `parseGumBallPayResponse` (`GumBallPayPp.cpp:269-294`):
1. Delete **every whitespace character** from the whole response (including inside values) (`:272-278`).
2. Split on `&` (`:279`).
3. Each part must contain `=` (else `InternalError(DepositFailToParseStatusResponse)`); key = before the first `=`, value = after it; **values are not URL-decoded** (`:282-291`).
4. Result: a JSON object string → string.

### 2.1 Sale form (create deposit link) — `requestDeposit` (`GumBallPayPp.cpp:57-257`)

`POST {payments.gum_ball_pay.deposit_api_address}` = `…/paynet/api/v2/sale-form/group/{group_id}`.

Preconditions:
1. `X-Real-Ip` must be present unless `ip_data.api_key == "INVALID_IP_DATA_API_KEY"` (`:63-66`).
2. Provider currencies (hints) must contain the base currency (`:110-120`).
3. `converted = fromBaseCurToPaymentCur(requested, base)` (identity for base input); failure → `DepositCurrencyConversionFailed` row, `{"error":…}` (`:122-127`).
4. No fee is computed for GumBallPay.

Player data query (`:134-149`): `player` left-joined with the active (`archived_at IS NULL`) email
and phone links, ordered by email-link `created_at DESC`; the first row is used (no emptiness check).

Form fields (`std::map`, so sent in alphabetical key order) (`:153-185`):

| Field | Format | Value |
|---|---|---|
| `client_orderid` | UUID | our transaction uuid |
| `order_desc` | string | **hard-coded `"Test Poker Deposit"`** |
| `first_name` | string | `player.first_name` |
| `last_name` | string | `player.second_name` |
| `birthday` | `YYYYMMDD` | `date::format("%Y%m%d", player.dob)` |
| `address1` | string | `player.address1` |
| `city` | string | `player.city` |
| `zip_code` | string | `player.zip` |
| `country` | ISO alpha-2 | `PlayerData::getCountryCodeByEmail(email)`: country of the player's **registration IP track** (`PlayerData.cpp:960-980`) |
| `phone` | string | latest active phone |
| `amount` | decimal string, 2 decimals, major units | `format("%.2f", converted/100.0)` |
| `email` | string | latest active email |
| `currency` | 3-letter code | setting `payments.gum_ball_pay.currency` (not the amount's currency) |
| `ipaddress` | IPv4 | `X-Real-Ip`, or the **hard-coded fallback `65.153.12.232`** if empty |
| `merchant_control` | string | **the secret control key itself** (setting `control_key`) |
| `redirect_success_url` | URL | `$WEBSITE_ADDRESS/depositsuccess` |
| `redirect_fail_url` | URL | `$WEBSITE_ADDRESS/depositfail` |
| `cardrefid` | string, optional | only if the client body has a 16-char `card_number`: mask = first 6 + `+` + last 4; the first `kyc_aml_card_status.verification_id` for `(player, mask)` (`:173-181`, `488-509`) |
| `control` | 40 hex, lowercase | see below |
| ~~`server_callback_url`~~ | | **commented out** (`:168`): no callback is requested |

`control` (`:183-185`):
```
control = sha1_hex_lower( group_id + client_orderid + amount_in_minor_units + email + control_key )
```
- `group_id`: setting `payments.gum_ball_pay.group_id` (the endpoint-group id).
- `amount_in_minor_units`: `std::to_string(converted.getAmount())`, integer cents (e.g. `1000`), **not** the `%.2f` string.
- Plain concatenation, no separators.

Response (parsed form):

| Key | Meaning | Used |
|---|---|---|
| `type` | must be `async-form-response`; otherwise `InternalError(DepositPreparationFailed, "<uuid>, error code: <error-code>, error message: <error-message>")` | `:222-227` |
| `redirect-url` | URL-encoded page URL → `web::uri::decode` → given to the player | `:229` |
| `paynet-order-id` | provider order id → stored as `externalTransactionId` (empty string if missing) | `:242` |
| `error-code`, `error-message` | error details (hyphenated keys) | `:225-226` |

HTTP status ≥ 400 → `ApiException` → `InternalError(DepositPreparationFailed, "gumBallPay deposit error: …")` (`:201-218`).

Our client response: `{"url": redirect, "transaction_uuid": uuid}` (`:256`).

### 2.2 Order status — `getGumBallPayTransactionById` (`GumBallPayPp.cpp:296-345`), used only by the poller

`POST {payments.gum_ball_pay.order_status_api_address}` = `…/paynet/api/v2/status/group/{group_id}`.

| Field | Value |
|---|---|
| `login` | setting `payments.gum_ball_pay.login` |
| `client_orderid` | our uuid |
| `orderid` | `paynet-order-id` stored at link time |
| `control` | `sha1_hex_lower(login + client_orderid + orderid + control_key)` (`:308-309`) |

HTTP ≠ 200 → `InternalError(DepositPreparationFailed, …)` (`:325-342`).

Response keys used by the poller (`:550-558`, `695-696`):

| Key | Meaning |
|---|---|
| `type` | must be `status-response`, else the poller throws (`:765-771`) |
| `status` | `approved` / `declined` / `error` / `filtered` / others (see 4) |
| `merchant-order-id` | our uuid (used to look up the transaction) |
| `paynet-order-id` | provider order id |
| `currency` | 3-letter code |
| `amount` | decimal major units |
| `email` | payer email; saved as the payment method `{"account": email}` |
| `bin`, `last-four-digits` | card mask `bin+last4` |
| `error_code`, `error_message` | read **with underscores** in the error branch (`:769-770`), unlike the hyphenated keys elsewhere |

### 2.3 Create card reference — `requestGumBallPayCardRefId` (`GumBallPayPp.cpp:430-486`) — **unused**

No call site. `POST {create_card_ref_api_address}` = `…/paynet/api/v2/create-card-ref/group/{group_id}`
with `login`, `client_orderid`, `orderid`, `control = sha1_hex_lower(login + client_orderid + orderid + control_key)`.
Success: `type == create-card-ref-response` and `status == approved` → `card-ref-id`.

---

## 3. Incoming callbacks

None. `processDepositWebhook` returns `{}` (`GumBallPayPp.cpp:259-262`), `server_callback_url` is
commented out (`:168`), and no route exists for the configured `deposit_webhook_url`
(`$API_PUBLIC_HOST/public/gumballpay/deposit_webhook`, `config.template:335`; routes in
`AccountAPI.cpp:1142-1153` have no GumBallPay entry).

### 3.1 Related endpoint: `POST /public/validate_card` (`AccountAPI::validateCardNumber`, `DepositAPI.cpp:889-984`)

Registered with JWT auth and `Permissions::Deposit` (`AccountAPI.cpp:1114`). GumBallPay-only.

1. `payment_provider_id` must be present (`:902-905`) and equal 8 (`:906-910`).
2. `card_number` must be 16 characters (`:912-916`); mask = first 6 + `+` + last 4 (`:917`), must match `^[0-9]{6}\+[0-9]{4}$` (`:919-922`).
3. If `kyc_aml_cards_data` (joined with `kyc_aml_card_status`) already has that mask for the player, return `{"requested_at": created_at.time_since_epoch().count()}` (`:924-934`).
4. Else, if setting `whitelist_emails` is non-empty: in a **detached thread**, email each address (subject `"Whitelist"`, body `"list"`, attachment `CardMask.csv` = base64 of the mask) (`:936-964`).
5. Return `{"requested_at": now in microseconds}` (`:966-970`). Nothing is stored.

---

## 4. Polling (`startCheckingDepositStatuses`, `GumBallPayPp.cpp:518-802`) — **never started**

`startCheckingDepositStatuses` has no call site. The call in `AccountAPI` start-up was commented out
(together with `InterkassaP2PPp::startCheckingWithdrawalStatuses`) and the comment was deleted in
commit `67625019` (2025-12-23). `stopCheckingDepositStatuses` is still called on shutdown
(`AccountAPI.cpp:470`) and is a no-op because the flag is false (`:806-809`).

What it would do, every `check_deposit_frequency_ms` (default 30000 ms, read once into a `static`,
`:788`), on a `std::async` thread that waits on a condition variable for shutdown (`:787-797`):

1. **Select pending deposits** (`getGumBallPayDepositRequests`, `:349-428`): subquery
   `SELECT MAX(id) AS lastId FROM transaction WHERE payment_provider_id = 8 GROUP BY uuid HAVING MAX(type_id) = 3`,
   joined back to `transaction` on `id = lastId`. No `LIMIT` (the configured `transactions_count` = 100 is never read).
2. **Expire** each row older than `now − time_allowed_to_use_deposit_link_ms` (default 600000 = 10 min): insert
   `DepositLinkExpired` (28) with the row's amount and `paynet-order-id`, reason `ExpireDepositLink` (row only). **No status query first** (`:385-414`).
3. For each younger row, call **order status** (2.2) (`:547-548`). If `type == status-response`:
   - Look up the latest row by `merchant-order-id` (`:560-579`). None → throw (aborts the whole batch).
   - Funds = `{RealMoney, currency}`, amount = `(money_t)(double(amount) * 100)` (truncation) (`:556-557,615`), converted to base (`:616`). ServiceError → `DepositCurrencyConversionFailed` row, `continue` (`:617-622`).
   - Map the status (table below).
4. Otherwise throw `InternalError(…error_code…)` (aborts the batch) (`:765-771`).
5. All exceptions are logged; the loop sleeps and repeats (`:774-797`).

| Paynet `status` | Our type (id) | Reason | Balance | Extra |
|---|---|---|---|---|
| `approved` | `DepositWebhookApprovedByPaymentProvider` (5) | `DepositApproveByPp` | **+ provider amount converted to base** | payment method `{"account": email}` upsert (`:626-664`); `notifyBalanceUpdated` + `notifyBonusesUpdated` (`:709-720`); checks the card mask against `kyc_aml_cards_data` and only **logs** if absent (`:694-707`) |
| `declined`, `error`, `filtered` | `DepositWebhookDeclinedByPaymentProvider` (7) | `DepositDeclineByPp` | none | `notifyBalanceUpdated(DepositDeclineByPp)` (`:722-763`) |
| anything else (`processing`, `unknown`, …) | — | — | — | retried next tick |
| (link older than the window) | `DepositLinkExpired` (28) | `ExpireDepositLink` | none | no notification |

---

## 5. Balance / DB effects

| Step | Type (id) | amount | fee | externalTransactionId | request | response | Balance | Where |
|---|---|---|---|---|---|---|---|---|
| Player request (generic) | 1 | requested base funds | — | — | **client body, including `card_number` (full PAN)** | — | — | `DepositAPI.cpp:383-391` |
| Conversion failure | 8 | failed funds | — | — | client body | error | — | `GumBallPayPp.cpp:75-108` |
| Provider threw (generic) | 4 | requested | — | — | client body | exception | — | `DepositAPI.cpp:512-536` |
| Link generated | 3 | converted (base) | **none** | `paynet-order-id` (may be `""`) | **the redirect URL** | none (raw provider response not stored) | — | `GumBallPayPp.cpp:231-254` |
| Poller: expired | 28 | row amount | — | `paynet-order-id` | — | — | — | `:387-413` |
| Poller: conversion failure | 8 | provider funds | — | `paynet-order-id` | — | status response JSON | — | `:584-613` |
| Poller: approved | 5 | provider amount → base | — | `paynet-order-id` | — | status response JSON | **+amount** | `:666-690` |
| Poller: declined | 7 | provider amount → base | — | `paynet-order-id` | — | status response JSON | — | `:724-748` |

Approval effects: `BalanceController.cpp:1031-1094` (deposit bonus, deposit-limit usage, `balance`, `transaction`, `balance_audit`).
`player_payment_method` upsert `(player, 8, data = {"account": "<email>"})`.
Reads: `player`, `email_per_player_link`, `email`, `phone_per_player_link`, `phone`, `ip_track`, `country`, `kyc_aml_card_status`, `kyc_aml_cards_data`.

After the link: `notifyBalanceUpdated(DepositLinkGenerationByPp)` (`DepositAPI.cpp:220-230`).

---

## 6. Settings (`payments.gum_ball_pay.*`, `Settings.cpp:478-495`, `config.template:326-343`)

| Key | Env var | Meaning |
|---|---|---|
| `whitelist_emails` | `POKERCASTA_GUMBALLPAY_WHITELIST_EMAILS` | JSON array; recipients of card-mask whitelist emails |
| `control_key` | `GUMBALLPAY_CONTROL_KEY` | **secret** merchant control key (SHA-1 checksums; also sent as `merchant_control`) |
| `login` | `GUMBALLPAY_LOGIN` | merchant login for status and create-card-ref |
| `deposit_api_address` | host + group id | sale-form URL |
| `order_status_api_address` | host + group id | status URL |
| `create_card_ref_api_address` | host + group id | create-card-ref URL |
| `success_url`, `fail_url` | `WEBSITE_ADDRESS` | browser redirects |
| `deposit_webhook_url` | `API_PUBLIC_HOST` + `/public/gumballpay/deposit_webhook` | **unused** (callback commented out, no route) |
| `currency` | `POKERCASTA_GUMBALLPAY_CURRENCY` | 3-letter currency sent in the sale form |
| `group_id` | `GUMBALLPAY_ENDPOINT_GROUP_ID` | endpoint group id (URL path and checksum) |
| `deposit_refresh_thread.transactions_count` | hard-coded 100 | **unused** |
| `deposit_refresh_thread.time_allowed_to_use_deposit_link_ms` | `POKERCASTA_GUMBALLPAY_TIME_ALLOWED_TO_USE_DEPOSIT_LINK_MS` | expiry window |
| `deposit_refresh_thread.check_deposit_frequency_ms` | `POKERCASTA_GUMBALLPAY_CHECK_DEPOSIT_FREQUENCY_MS` | poll period |

Defined in `defaults.py:82,85` but read nowhere: `POKERCASTA_GUMBALLPAY_CARD_VALIDATION_DELAY`, `POKERCASTA_GUMBALLPAY_QA_IDS`.

---

## 7. Nuances

1. Paynet API v2 conventions: form-encoded requests (multipart here), `key=value&` responses, URL-encoded values, hyphenated keys (`paynet-order-id`, `redirect-url`, `error-message`), SHA-1 `control`.
2. Sale-form `control` uses the amount in **minor units** while the `amount` field is `%.2f` major units.
3. Sale-form `control` starts with the **endpoint group id**; status and create-card-ref `control` start with the **login**.
4. Correlation: our uuid is `client_orderid` / `merchant-order-id`; provider id is `paynet-order-id` / `orderid`.
5. The credit uses the **provider's** reported amount and currency (unlike P2Pay/MonoFop).
6. The sale form needs full KYC-ish personal data (name, birthday, address, city, zip, country, phone, email).
7. `country` comes from the registration IP, not from the player's address.
8. `cardrefid` lookup keys on the card mask `123456+7890`.
9. The redirect URL must be URL-decoded once.
10. Expiry window is 10 minutes by default and expiry does not ask the provider first.

---

## 8. Bugs and smells

| # | Location | What is wrong | Impact |
|---|---|---|---|
| 1 | `GumBallPayPp.cpp:518`, no call site (removed in `67625019`); `:168`, `:259-262` | The poller is never started, no callback is requested, and no webhook route exists. | **Deposits are never completed or expired.** A player can still create links (#14), pay, and never be credited. |
| 2 | `DepositAPI.cpp:387` (with `card_number` from `GumBallPayPp.cpp:68`) | The whole client body, including the **full 16-digit card number**, is stored in `transaction.request`. | PAN at rest in the database: PCI DSS violation. |
| 3 | `GumBallPayPp.cpp:151,164,166` | `amount` is in the base currency (USD) but `currency` is a separate setting (default `EUR`). | The player is charged the right number in the wrong currency (10 USD requested → 10 EUR charged). |
| 4 | `GumBallPayPp.cpp:169` | Sends the secret `merchant_control` key as a form field. | The secret leaves our system in every request (Paynet does not define this field). |
| 5 | `DepositAPI.cpp:915,921`, `api/src/api/utils/ResponseUtils.cpp:39` | `/public/validate_card` echoes the full PAN in the 400 error text, and bad-request logging prints the request body. | PANs in responses and logs. |
| 6 | `GumBallPayPp.cpp:488-509`, `V1.327…sql:9` | `card_masks.card_ref_id` was dropped; the code now sends `kyc_aml_card_status.verification_id` (a KYC provider id) as `cardrefid` (TODO at `:490` admits doubt). | A bogus `cardrefid` is sent; the provider likely rejects the sale. |
| 7 | `GumBallPayPp.cpp:139-162`, `PlayerData.cpp:979` | `playerRow.front()` and `result.front()` without emptiness checks; `dob.value()` on a nullable column; the phone join can multiply rows. | Undefined behaviour or exceptions for players without email, IP track or date of birth. |
| 8 | `GumBallPayPp.cpp:155`, `:167` | `order_desc = "Test Poker Deposit"`; fallback IP `65.153.12.232`. | Test strings in production; a fake IP sent for anti-fraud. |
| 9 | `GumBallPayPp.cpp:272-278` | Strips all whitespace from the response and never URL-decodes values (except `redirect-url`). | Mangled error messages; any value with spaces or encoded characters is wrong. |
| 10 | `GumBallPayPp.cpp:385-414` | Expires links without asking the provider. | A payment completed after 10 minutes is lost (if the poller were on). |
| 11 | `GumBallPayPp.cpp:367` | `HAVING MAX(type_id) = 3` relies on enum numbers; a conversion-failure row (8) written by the poller itself (`:591`) raises the max. | That deposit is never polled or expired again (stuck). |
| 12 | `GumBallPayPp.cpp:578`, `:767` | `throw` inside the per-item loop aborts the whole batch. | One bad order blocks every later order on every tick until it expires. |
| 13 | `GumBallPayPp.cpp:557` | `(money_t)(double * 100)` truncates. | `10.29` → 1028 cents: under-credit by one cent. |
| 14 | `DepositAPI.cpp:314-511`; `V1.177…sql` | No `active`/`archived_at` check; GumBallPay is archived. | Links can still be created with `payment_provider_id = 8`. |
| 15 | `GumBallPayPp.cpp:769-770` vs `:225-226` | `error_code`/`error_message` (underscores) vs `error-code`/`error-message`. | Empty error details in poller logs. |
| 16 | `GumBallPayPp.cpp:371-383` | No `LIMIT`; `transactions_count` unused (`Settings.cpp:490-491`). | Unbounded scan of all GumBallPay transactions every tick. |
| 17 | `GumBallPayPp.cpp:525` | No distributed lock and no `FOR UPDATE`. | Several instances would poll and credit the same order twice. |
| 18 | `GumBallPayPp.cpp:236-250` | Link row stores the redirect URL as `request` and nothing as `response`; no fee. | The raw provider answer is lost; fee reporting is empty. |
| 19 | `DepositAPI.cpp:936-964` | `/public/validate_card` emails the mask on every call, from a detached thread, and stores nothing. | Email spam; no record of what was sent; the thread can outlive shutdown. |
| 20 | `DepositAPI.cpp:932` vs `:970` | `requested_at` is a DB timestamp's raw `count()` in one branch and microseconds in the other. | Units may differ between the two answers. |
| 21 | `defaults.py:49-51` | A GumBallPay control key and login are committed in the defaults script (sandbox, by their names). | Secret in the repository; rotate it and don't port the value. |
| 22 | `GumBallPayPp.cpp:460,471-472` | Dead create-card-ref: builds `InternalErrorException` from the HTTP status and reason phrase; `lexical_cast<size_t>(error-code)` can throw. | Dead code with wrong error handling. |
| 23 | `GumBallPayPp.cpp:788` | Poll frequency cached in a function-local `static`. | Settings reload is ignored. |
| 24 | `GumBallPayPp.cpp:27` | Unused include of `cryptonite-hmacpp/hmac.h`. | Noise. |

---

## 9. Draft typed contract

```yaml
provider: gumballpay            # Paynet API v2 dialect
base_url: https://{host}/paynet/api/v2          # host = POKERCASTA_GUMBALLPAY_URL
path_params:
  group_id: { type: string }    # GUMBALLPAY_ENDPOINT_GROUP_ID
response_encoding: form         # "key=value&key=value", values URL-encoded

enums:
  PaynetResponseType:   { type: string_enum, values: [async-form-response, status-response, create-card-ref-response, validation-error, error] }
  PaynetOrderStatus:    { type: string_enum, values: [approved, declined, error, filtered, processing, unknown] }
  # approved -> credit; declined|error|filtered -> declined; others -> keep polling

operations:
  - name: saleForm
    method: POST
    path: /sale-form/group/{group_id}
    body: multipart::PaynetSaleFormRequest
    responses:
      200: form::PaynetSaleFormResponse
  - name: orderStatus
    method: POST
    path: /status/group/{group_id}
    body: multipart::PaynetStatusRequest
    responses:
      200: form::PaynetStatusResponse
  - name: createCardRef                       # unused today
    method: POST
    path: /create-card-ref/group/{group_id}
    body: multipart::PaynetStatusRequest      # same fields as status
    responses:
      200: form::PaynetCardRefResponse

models:
  PaynetSaleFormRequest:
    client_orderid:       { type: string, format: uuid }
    order_desc:           { type: string }
    first_name:           { type: string }
    last_name:            { type: string }
    birthday:             { type: string, pattern: '^[0-9]{8}$' }       # YYYYMMDD
    address1:             { type: string }
    city:                 { type: string }
    zip_code:             { type: string }
    country:              { type: string, pattern: '^[A-Z]{2}$' }
    phone:                { type: string }
    amount:               { type: string, pattern: '^[0-9]+\.[0-9]{2}$' } # major units
    email:                { type: string }
    currency:             { type: string, pattern: '^[A-Z]{3}$' }
    ipaddress:            { type: string }
    redirect_success_url: { type: string, format: url }
    redirect_fail_url:    { type: string, format: url }
    server_callback_url:  { type: optional<string> }   # not sent today
    cardrefid:            { type: optional<string> }
    control:              { type: string, pattern: '^[0-9a-f]{40}$' }
    # control = sha1_hex_lower(group_id + client_orderid + amount_minor_units + email + control_key)
    # (today also sends merchant_control = control_key: do not port)
  PaynetSaleFormResponse:
    type:              { type: PaynetResponseType }
    paynet-order-id:   { type: optional<string> }
    merchant-order-id: { type: optional<string> }
    serial-number:     { type: optional<string> }
    redirect-url:      { type: optional<string> }       # URL-encoded
    error-message:     { type: optional<string> }
    error-code:        { type: optional<string> }
  PaynetStatusRequest:
    login:          { type: string }
    client_orderid: { type: string, format: uuid }
    orderid:        { type: string }                     # paynet-order-id
    control:        { type: string, pattern: '^[0-9a-f]{40}$' }
    # control = sha1_hex_lower(login + client_orderid + orderid + control_key)
  PaynetStatusResponse:
    type:              { type: PaynetResponseType }      # status-response
    status:            { type: PaynetOrderStatus }
    merchant-order-id: { type: string }
    paynet-order-id:   { type: string }
    amount:            { type: string }                  # decimal major units
    currency:          { type: string }
    email:             { type: optional<string> }
    bin:               { type: optional<string> }
    last-four-digits:  { type: optional<string> }
    error-message:     { type: optional<string> }
    error-code:        { type: optional<string> }
  PaynetCardRefResponse:
    type:        { type: PaynetResponseType }            # create-card-ref-response
    status:      { type: PaynetOrderStatus }             # approved
    card-ref-id: { type: optional<string> }
    error-code:  { type: optional<string> }

callbacks: []      # none today; Paynet supports server_callback_url if we turn it on
```
