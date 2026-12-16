# Kvitum (`KvitumPp`) — source notes

Source of truth: `services/account_service` at branch `feature/double-entry-ledger` (HEAD `b43f483e4`).
Paths below are relative to `services/account_service/`. Short names used in citations:

| Short name | Path |
|---|---|
| `KvitumPp.h` | `api/include/api/endpoints/deposit/KvitumPp.h` |
| `KvitumPp.cpp` | `api/src/api/endpoints/deposit/KvitumPp.cpp` |
| `DepositAPI.cpp` | `api/src/api/endpoints/deposit/DepositAPI.cpp` |
| `AccountAPI.cpp` | `api/src/api/AccountAPI.cpp` |
| `BasePp.cpp` | `api/src/api/endpoints/deposit/BasePp.cpp` |
| `ExchangeCalculator.cpp` | `api/src/api/endpoints/deposit/ExchangeCalculator.cpp` |
| `BalanceController.cpp` | `api/src/api/endpoints/balance/BalanceController.cpp` |
| `Settings.cpp` | `api/src/api/Settings.cpp` |
| `config.template` | `api/config/config.local.template` |
| `defaults.py` | `scripts/set_default_env_variables.py` |
| `swagger.yaml` | `api/swagger.yaml` (our own API spec, also used to generate the test client) |
| `KvitumPpTests.cpp` | `api/tests/src/tests/KvitumPpTests.cpp` |

Summary: Kvitum is a **hosted-payment-page** provider. We never make a server-to-server HTTP call to
Kvitum. We build a signed redirect URL that the player's browser opens; Kvitum then POSTs a
form-encoded callback to us. Deposits only, UAH only. The provider is archived in the DB, but the
deposit path does not check that (see Bugs).

---

## 1. Identity

| Item | Value | Where |
|---|---|---|
| Enum | `engine::api::PaymentProvider::Kvitum = 10` | `api/engine/include/engine/api/PaymentProvider.h:21` |
| Name string | `"Kvitum"` (to/from string) | `api/engine/src/PaymentProvider.cpp:34,64` |
| `payment_provider.id` | `10`, name `'Kvitum'`, `currency = 6` (UAH) | `api/migrations/V1.168__add_kvitum_payment_provider.sql:18` |
| QA player source | `player_source_type(8, 'KvitumQA')` | `V1.168…sql:21`; enum `PlayerSource::KvitumQA` (`api/include/api/endpoints/admin/PlayerSource.h:20`) |
| Payment methods | Card payments on the Kvitum page. The code comment names the payways `card_uah` and `privatbank_uah` (`KvitumPp.cpp:71`). We do **not** send a payway; Kvitum picks it on its page and echoes it back in `payway`. | `KvitumPp.cpp:71-72`, `swagger.yaml:6182-6185` |
| Currencies | Deposit is always sent in **UAH** (`depositCurrency` is hard-coded, `KvitumPp.cpp:267`). The code knows the ISO-4217 numeric codes UAH=980, USD=840, EUR=978 (`KvitumPp.cpp:373-377`, `391-395`). | |
| Deposit | Yes (`requestDeposit`, `processDepositWebhook`) | `KvitumPp.cpp:210-348`, `38-208` |
| Withdrawal | No. `requestWithdrawal`, `processWithdrawalWebhook`, `approveWithdrawalByPrm`, `approveDepositByPrm` are stubs that return `{}` | `KvitumPp.cpp:28-36`, `467-477` |
| Class shape | Derives from `IPaymentProvider` directly, **not** `BasePp`; still calls the static `BasePp::calculateFee` | `KvitumPp.h:12`, `KvitumPp.cpp:280` |

### Migrations that touch Kvitum

| Migration | Effect |
|---|---|
| `V1.168__add_kvitum_payment_provider.sql` | Inserts provider 10 (UAH): min_deposit 900, max_deposit 110000, default 900, hints `[900, 1000, 1500, 2500, 5000]`, all withdrawal limits 0; adds player source 8 `KvitumQA`. |
| `V1.191__update_default_pp_hints_and_disable_interkassa.sql:14-18` | default_deposit 900, hints `[900, 1200, 1500, 2000, 2500, 5000]`. |
| `V1.207__add_deposit_fee_and_new_deposit_promo_tables.sql:13-15` | Adds column `payment_provider.deposit_fee_ratio`; sets Kvitum to **0.09**. |
| `V1.211__create_hints_per_currency_per_payment_provider_table.sql:33` | Moves limits into `hints_per_currency_per_payment_provider`: row `(currency 3=USD, pp 10)` min 900, max 110000, default 900, hints `[900,1200,1500,2000,2500,5000]`, withdrawal 0/0/500/`[]`. Drops the old limit columns from `payment_provider`. |
| `V1.245__add_casta_pay_payment_provider_and_new_currencies.sql:25-35` | Adds `withdrawal_steps`; Kvitum gets the `else '[0]'` branch. |
| `V1.249__add_insufficient_payment_provider_hints.sql:5` | Adds row `(pp 10, currency 6=UAH)` min 20000, max 2999900, default 0, hints `[0]`. **This UAH row is what makes the "UAH supported" check in `requestDeposit` pass** (`KvitumPp.cpp:260-271` reads currencies from this table via `ExchangeCalculator.cpp:200-211`). |
| `V1.284__update_p2pay_deposit_hints.sql:5-7` | `active = 0, archived_at = now()` for Kvitum. |

Currency ids: 3 = USD (`V1.002__balance.db.sql:52`), 6 = UAH (`V1.067__paysoft_payment_provider.sql:3`).
Limit values are in cents of the row's currency (e.g. 900 = 9.00 USD).

---

## 2. Outgoing calls to the provider

**There is no server-to-server call.** The only "call" is a URL that we build and hand to the
player's browser, which opens it with a plain GET.

### 2.1 Hosted payment page redirect (browser GET)

Built in `KvitumPp::requestDeposit` (`KvitumPp.cpp:283-296`). Template (`KvitumPp.cpp:283-285`):

```
{deposit_base_url}/{lang}/pay?amount={amount}&currency={currency}&shop_id={shop_id}&sign={sign}
  &shop_order_id={shop_order_id}&failed_url={failed_url}&success_url={success_url}
  &customer_id={customer_id}&callback_url={callback_url}&callback_rejected_url={callback_rejected_url}
```

(one line in the code; the parameter order above is the exact order used).

| Param | Type / format | How it is computed | Where |
|---|---|---|---|
| base URL | string | setting `payments.kvitum.deposit_base_url` (env `POKERCASTA_KVITUM_BASE_URL`, default `https://pay.kvitum.net`) | `KvitumPp.cpp:291`, `config.template:354`, `defaults.py:89` |
| `{lang}` path segment | 2-letter code | `getDepositPageLanguageCode(playerId)`: the player's app language (`language.iso6391` via `PlayerData::getAppLanguage`) if it is in setting `deposit_page_languages` **and** is not `"ua"`, else `"uk"`. Note: fallback is `"uk"`, not `"en"`. Comment: Kvitum supports `uk`, `ru`, `en`, `pl`. | `KvitumPp.cpp:289,363-369`, `KvitumPp.h:46`, `api/src/api/endpoints/admin/PlayerData.cpp:216-228` |
| `amount` | **integer, whole hryvnias**, no decimals (e.g. `457`) | `ceil(convertedUAHcents/100.0 + feeUAHcents/100.0)` — see 2.2 | `KvitumPp.cpp:281` |
| `currency` | ISO-4217 numeric, decimal (`980`) | `currencyToKvitumCurrencyCode(UAH)` | `KvitumPp.cpp:292,371-386` |
| `shop_id` | unsigned 16-bit integer | setting `payments.kvitum.merchant_id` (parsed as `uint16_t`, `Settings.cpp:512`) | `KvitumPp.cpp:292` |
| `sign` | 64 lowercase hex chars | see 2.3 | `KvitumPp.cpp:293-294,406-430` |
| `shop_order_id` | UUID string | our transaction uuid (`transactionInfo.second`, generated in `DepositAPI.cpp:317`) | `KvitumPp.cpp:295` |
| `failed_url` | URL | setting `payments.kvitum.fail_url` = `$WEBSITE_ADDRESS/depositfail` | `KvitumPp.cpp:295`, `config.template:359` |
| `success_url` | URL | setting `payments.kvitum.success_url` = `$WEBSITE_ADDRESS/depositsuccess` | `KvitumPp.cpp:295`, `config.template:358` |
| `customer_id` | integer | our `playerId` | `KvitumPp.cpp:295` |
| `callback_url` | URL | setting `payments.kvitum.deposit_webhook_url` = `$API_PUBLIC_HOST/public/kvitum/deposit_webhook` | `KvitumPp.cpp:296`, `config.template:356` |
| `callback_rejected_url` | URL | **the same** webhook URL | `KvitumPp.cpp:296` |

- Values are inserted with `boost::format`, **not URL-encoded** (`KvitumPp.cpp:290-296`).
- Headers / timeouts / retries: none (no HTTP call by us).
- Errors: any exception while formatting → `InternalErrorException(DepositPreparationFailed, "Kvitum redirectUrl preparation error: …")` (`KvitumPp.cpp:298-306`). Unsupported currency → `InternalErrorException(DepositCurrencyConversionFailed, "No Kvitum code exists for this currency")` (`KvitumPp.cpp:380-383`).
- Response to our client (`POST /public/deposit`): `{"url": redirectUrl, "transaction_uuid": uuid}` (`KvitumPp.cpp:347`, relayed by `DepositAPI.cpp:215-232`).

### 2.2 Amount computation (step by step)

Input `parameters.first` = requested funds from the client (`amount` in cents, `money_type`, `currency`; `DepositAPI.cpp:62-95`). It must be in the base real-money currency (`payments.general.real_money_currency`, `config.template:279`), otherwise conversion fails (`ExchangeCalculator.cpp:182-192`).

1. Optional guard: if `customerIp` (header `X-Real-Ip`, `DepositAPI.cpp:181`) is empty and `ip_data.api_key != "INVALID_IP_DATA_API_KEY"` → `BadRequest(DepositEmptyXRealIp)` (`KvitumPp.cpp:216-219`). The IP is not used otherwise.
2. Read provider currencies from `hints_per_currency_per_payment_provider` for pp 10; empty → `InternalError(FundsInvalidCurrency)`; UAH absent → `InternalError(FundsInvalidCurrency)` (`KvitumPp.cpp:260-271`).
3. `convertedFunds = ExchangeCalculator::fromBaseCurToPaymentCur(requested, UAH)` (`KvitumPp.cpp:273`). For UAH↔base it uses the fixed setting `uah_to_usd_rate` (an integer, UAH per USD × 100, e.g. 4150 = 41.50) when set, else the external exchange-rate API cached in Redis (`ExchangeCalculator.cpp:139-180`). Result rounded with `std::lrint(amount*100)`.
   ServiceError → writes a `DepositCurrencyConversionFailed` row and returns `{"error":{code,description}}` (`KvitumPp.cpp:274-278`, lambda `225-258`).
4. `fee = BasePp::calculateFee(db, convertedFunds, isDeposit=true, Kvitum)` (`KvitumPp.cpp:280`): reads `payment_provider.deposit_fee_ratio` (0.09) and `deposit_fee_funds`; `fee = ceil(x/(1-r) - x)` cents + fixed fee funds (`BasePp.cpp:53-80`).
5. `amount = ceil(converted/100.0 + fee/100.0)` → **whole UAH, rounded up** (`KvitumPp.cpp:281`).

Worked example: request 1000 USD cents, rate 41.50 → converted 41500 UAH cents; fee = ceil(41500/0.91 − 41500) = 4105; amount = ceil(415.00 + 41.05) = **457**.

### 2.3 Request signature (`sign`) — `createRequestSignature` (`KvitumPp.cpp:406-430`)

Kvitum rule (code comment and reference link, `KvitumPp.cpp:409-411`): the mandatory params sorted alphabetically by name, values joined with `:`, then the secret key appended **without** a separator, SHA-256, hex.

1. Mandatory params in alphabetical order: `amount`, `currency`, `shop_id`, `shop_order_id`.
2. `data = "{amount}:{currencyCode}:{shopId}:{orderId}{secretKey}"` (template `"%1%:%2%:%3%:%4%%5%"`, `KvitumPp.cpp:412,416-417`).
   - `amount`: the same integer as in the URL (`457`).
   - `currencyCode`: `980`.
   - `shopId`: merchant id as decimal.
   - `orderId`: our transaction uuid.
   - `secretKey`: setting `payments.kvitum.secret_key`.
3. `sign = lowercase(hex(SHA256(data)))` (`OpenSSLTools::encodeSha256Hex` returns uppercase hex via `boost::algorithm::hex`, then `to_lower_copy`; `KvitumPp.cpp:419`, `api/src/api/OpenSSLTools.cpp:160-173`).
4. Errors → `InternalError(DepositPreparationFailed, "Failed to create request sign…")` (`KvitumPp.cpp:421-429`).

Only these four values are signed: `callback_url`, `success_url`, `failed_url`, `customer_id` and `lang` are unsigned.

---

## 3. Incoming callback (deposit webhook)

### 3.1 Route

- `POST /public/kvitum/deposit_webhook`, registered with `ZeroValidator` (no auth, no body pre-parsing) (`AccountAPI.cpp:1146`).
- Handler `AccountAPI::processKvitumDepositWebhook` (`DepositAPI.cpp:1111-1173`) → `KvitumPp::processDepositWebhook` (`KvitumPp.cpp:38-208`).
- The same URL is used for success and rejection callbacks (`callback_url` = `callback_rejected_url`).

### 3.2 Body parsing

`body = web::http::uri::split_query(web::http::uri::decode(request.body()))` (`DepositAPI.cpp:1121`):
the raw body is treated as `application/x-www-form-urlencoded`; it is **URL-decoded first, then split on `&`/`=`**. The result is a JSON object of string → string. `+` is **not** turned into a space at this stage.

Our `swagger.yaml:6146-6255` declares `consumes: multipart/form-data` for this route (used only by the generated test client) — inconsistent with the parser (see Bugs).

### 3.3 Payload fields

All values arrive as strings. Example values from `swagger.yaml:6156-6244`.

| Field | Example | Used for |
|---|---|---|
| `shop_order_id` | our uuid | transaction lookup (`KvitumPp.cpp:41`) |
| `sign` | 64 hex | signature (`KvitumPp.cpp:40`) |
| `status` | `success` | status mapping (`KvitumPp.cpp:128-130`) |
| `client_price` | `332.0` | amount actually paid (`KvitumPp.cpp:76`) |
| `ps_currency` | `980` | currency of `client_price` (`KvitumPp.cpp:75`) |
| `is_test` | `true` | selects a hard-coded test key (`KvitumPp.cpp:357-358`) — **never sent by Kvitum** (swagger description) |
| `callback_url`, `callback_rejected_url`, `created` (`2023-08-28 11:55:09`), `customer_id`, `description`, `failed_url`, `ip_address`, `is_overwritten`, `lang`, `payer_account`, `payment_id` (`67896133`), `payway` (`card_uah`), `processed`, `ps_data` (`{}`), `shop_amount`, `shop_currency`, `shop_id`, `shop_refund` (`305.44`), `success_url` | | signature only; stored verbatim in `transaction.response` |

### 3.4 Processing order (`KvitumPp.cpp:38-208`)

1. Read `sign` and `shop_order_id` (`:40-41`).
2. Look up the **latest** `transaction` row with `uuid = shop_order_id` (`ORDER BY id DESC LIMIT 1`), reading id, playerId, typeId, moneyTypeId, currencyId, amount, fee, playerPaymentMethodId, paymentProviderId (`:43-56`). None → `BadRequest "No transaction found by uuid: …"` (`:58-61`). `paymentProviderId` is selected but **not checked**.
3. Verify the signature (3.5). Fail → `BadRequest "Signature check failed"` (`:62-65`).
4. If the latest row's type is `DepositWebhookApprovedByPaymentProvider` (5) → `BadRequest "transaction is already finished"` (`:66-69`).
5. Compute paid funds: money type from the row, currency from `ps_currency` (980/840/978 → UAH/USD/EUR, else `InternalError`), amount = `lexical_cast<money_t>(lexical_cast<double>(client_price) * 100)` (`:73-76`). Comment: for `card_uah` and `privatbank_uah` the payer can change the amount on the page, so we credit what was actually paid (`:71-72`).
6. Convert to base currency (`:117`). ServiceError → writes a `DepositCurrencyConversionFailed` row (with `body.dump()` as request and the error text as response) and throws `InternalErrorException` → HTTP 500 (`:118-123`, lambda `:82-115`).
7. Subtract the fee stored on the latest row: `delta = base − row.fee` (`:125-126`). The fee is in base-currency cents (written at link generation, see section 5).
8. Map status (3.6) and write the row / credit the balance (section 5).

### 3.5 Callback signature verification (`checkSignatures` `KvitumPp.cpp:350-361`, `createWebhookSignature` `KvitumPp.cpp:432-465`)

1. If `sign` is empty or the body is empty → fail (`:352-355`).
2. Key selection: if body field `is_test == "true"` the key is the **literal string** `"DummySecretKey"`, else setting `payments.kvitum.secret_key` (`:357-358`).
3. Fixed field whitelist, iterated in `std::set` order (byte-wise alphabetical) (`:436-440`):
   `callback_rejected_url, callback_url, client_price, created, customer_id, description, failed_url, ip_address, is_overwritten, lang, payer_account, payment_id, payway, processed, ps_currency, ps_data, shop_amount, shop_currency, shop_id, shop_order_id, shop_refund, status, success_url`.
   (`sign` and `is_test` are not in the list; any other field Kvitum sends is ignored.)
4. For each field present in the body whose value is non-empty and not the string `"null"`: append `value + ":"` (`:442-453`).
5. Remove the trailing `:` (`:456`).
6. URL-decode the concatenated string **again** (`web::http::uri::decode`, `:457`) — the body was already decoded once in `DepositAPI.cpp:1121`.
7. Replace every `+` with a space (`:460`).
8. Append the secret key with no separator (`:462`).
9. `expected = lowercase(hex(SHA256(string)))` (`:464`); compare with `sign` by plain `==` (`:360`, not constant-time).

So Kvitum's callback rule is: all non-empty, non-null params, alphabetical by name, values (form-decoded, `+` = space) joined with `:`, then the secret key appended, SHA-256 lowercase hex.

### 3.6 Status mapping

| Kvitum `status` | Our transaction type (id) | UpdateBalanceReason | Balance effect | Notification (handler) |
|---|---|---|---|---|
| `success` | `DepositWebhookApprovedByPaymentProvider` (5) | `DepositApproveByPp` | credit `delta` | `notifyBalanceUpdated(DepositApproveByPp, delta)` + `notifyBonusesUpdated` (`DepositAPI.cpp:1136-1144`) |
| anything else (including empty) | `DepositWebhookDeclinedByPaymentProvider` (7) | `DepositDeclineByPp` | none (row only) | `notifyBalanceUpdated(DepositDeclineByPp)` (`DepositAPI.cpp:1146-1152`) |

Source: `KvitumPp.cpp:128-130`.

### 3.7 Idempotency / duplicates

- Only guard: the latest row for the uuid must not be type 5 (`KvitumPp.cpp:66-69`).
- A repeated decline inserts another type-7 row each time.
- A `success` after a decline still credits.
- No row lock (`SELECT … FOR UPDATE`) and no unique constraint: two concurrent `success` callbacks can both pass step 4 and credit twice.

### 3.8 Response we return

| Case | HTTP | Body | Where |
|---|---|---|---|
| Approved or declined | 200 | plain text `OK` (`text/plain`). Kvitum requires exactly `OK`, without quotes or braces (comment `DepositAPI.cpp:1115-1116`) | `DepositAPI.cpp:1143,1151`, `ResponseUtils.cpp:56-65` |
| `processDepositWebhook` returned `{}` (never happens) | 200 | `OK` | `DepositAPI.cpp:1124-1128` |
| `BadRequestException` (unknown uuid, bad signature, already finished) | 400 | JSON string of the message, e.g. `"Signature check failed"` | `DepositAPI.cpp:1162-1165`, `api/src/api/utils/ResponseUtils.cpp:32-42` |
| Anything else (conversion failure, bad `ps_currency`, `lexical_cast` failure) | 500 | `{"error":{"code":0,"description":"internal error"}}` | `DepositAPI.cpp:1166-1173`, `ResponseUtils.cpp:7-18` |

---

## 4. Polling / status checks

None. No status API call exists. A deposit with no callback stays at `DepositLinkGeneratedByPaymentProvider` forever (no expiry job for Kvitum).

---

## 5. Balance / DB effects per step

All rows go to table `transaction` (`account_db::Transaction`) through `BalanceController::updateBalance` → `saveTransaction` (`BalanceController.cpp:769-…`). `TransactionParams` positional fields are: type, fee, countryTax, paymentProvider, playerPaymentMethodId, uuid, externalTransactionId, request, response, transactionId, … (`api/include/api/endpoints/balance/TransactionParams.h:15-31`).

| Step | Row type (id) | amount / currency | fee | externalTransactionId | request | response | Balance | Where |
|---|---|---|---|---|---|---|---|---|
| Player asks to deposit (generic, before Kvitum code) | `DepositRequestedByPlayer` (1) | requested base funds | — | — | client JSON body | — | none | `DepositAPI.cpp:383-391` (player row locked first, `:323-324`) |
| Limit or balance failure (generic) | `DepositRequestedByPlayerFailed` (2) | requested | — | — | body | error text | none | `DepositAPI.cpp:326-376` |
| Conversion failure in `requestDeposit` | `DepositCurrencyConversionFailed` (8) | the funds that failed | — | — | client body | error text | none | `KvitumPp.cpp:225-258` |
| Any exception thrown by `requestDeposit` (generic) | `DepositLinkGenerationByPaymentProviderFailed` (4) | requested | — | — | body | exception text | none | `DepositAPI.cpp:512-536` |
| Link generated | `DepositLinkGeneratedByPaymentProvider` (3) | `fromPaymentCurToBaseCur(requested)` (base currency; normally identical to the request) | **fee converted to base cents** | NULL | **the redirect URL** | NULL | none | `KvitumPp.cpp:308-345` |
| Callback conversion failure | `DepositCurrencyConversionFailed` (8) | paid funds | — | — | callback `body.dump()` | error text | none | `KvitumPp.cpp:82-115` |
| Callback declined | `DepositWebhookDeclinedByPaymentProvider` (7) | `delta` (base) | row.fee | **our own uuid** | — | callback `body.dump()` | none | `KvitumPp.cpp:131-147` |
| Callback approved | `DepositWebhookApprovedByPaymentProvider` (5) | `delta` (base) | row.fee | **our own uuid** | — | callback `body.dump()` | **+delta** | `KvitumPp.cpp:181-203` |

Approval side effects (`BalanceController::depositApproveByPaymentProvider`, `BalanceController.cpp:1031-1094`): rejects a negative delta (`logic_error`); `updateDepositBonus`; deposit-limit usage reset and increment (`PlayerLimitStorage`); `balance.amount += delta`; insert the `transaction` row; `balance_audit` row with reason `DepositApproveByPp`.

Before approving, `player_payment_method` gets a lookup-or-insert of `(player_id, payment_provider_id = 10, data = "")`; its id goes into the transaction (`KvitumPp.cpp:149-179`). Errors in that helper are swallowed (logged, returns nullopt).

After the link is created: `notifyBalanceUpdated(DepositLinkGenerationByPp)` (`DepositAPI.cpp:220-230`).

Reads: `hints_per_currency_per_payment_provider` (currencies), `payment_provider` (fees, `PaymentProviderMysqlImpl`), `settings` and `language` (page language), Redis (exchange rate cache).

---

## 6. Settings

| Key (`payments.kvitum.*`) | Env var | Meaning | Where |
|---|---|---|---|
| `deposit_base_url` | `POKERCASTA_KVITUM_BASE_URL` | Kvitum payment page base (prod default `https://pay.kvitum.net`) | `Settings.cpp:513`, `config.template:354`, `defaults.py:89` |
| `deposit_page_languages` | `POKERCASTA_KVITUM_DEPOSIT_PAGE_LANGUAGES` | JSON array of allowed page languages (default `["uk","en","pl"]`) | `Settings.cpp:515`, `config.template:355`, `defaults.py:90` |
| `deposit_webhook_url` | `API_PUBLIC_HOST` + `/public/kvitum/deposit_webhook` | sent as `callback_url` and `callback_rejected_url` | `Settings.cpp:514`, `config.template:356` |
| `secret_key` | `POKERCASTA_KVITUM_SECRET_KEY` | **secret**; signs requests and callbacks (do not copy values) | `Settings.cpp:509`, `config.template:357` |
| `success_url` | `WEBSITE_ADDRESS` + `/depositsuccess` | browser redirect after success | `Settings.cpp:510`, `config.template:358` |
| `fail_url` | `WEBSITE_ADDRESS` + `/depositfail` | browser redirect after failure | `Settings.cpp:511`, `config.template:359` |
| `merchant_id` | `POKERCASTA_KVITUM_MERCHANT_ID` | `shop_id`, **must fit `uint16_t`** | `Settings.cpp:512`, `config.template:360` |

Other inputs used: `payments.general.real_money_currency` (base currency, `config.template:279`), `…uah_to_usd_rate` (`config.template:273`, fixed UAH rate × 100), `ip_data.api_key` (only to decide whether an empty `X-Real-Ip` is an error), DB `payment_provider.deposit_fee_ratio` / `deposit_fee_funds`.

---

## 7. Nuances (easy to lose in a port)

1. No server-to-server API: the "client" is a URL builder plus a callback verifier.
2. `amount` is **whole UAH, rounded up** (`ceil`), formatted as an integer, and the same string goes into the signature (`KvitumPp.cpp:281,416`). So the player pays up to 0.99 UAH more than requested + fee; that extra is credited, because the callback credits `client_price` (worked example: 10.00 USD request, 457 UAH paid → about 11.01 USD converted − 0.99 USD fee = **10.02 USD** credited).
3. The request signature uses `:` between values but **no** `:` before the secret key; same for the callback signature (`KvitumPp.cpp:412`, `455-462`).
4. Callback signature: only the 23 whitelisted fields; empty values and the literal string `"null"` are skipped; byte-wise alphabetical order; `+` → space; decode; lowercase hex.
5. The credited amount comes from the **callback** (`client_price` in `ps_currency`), not from our stored amount, because the payer may change the amount on the page (`KvitumPp.cpp:71-76`). The fee stored at link time (base-currency cents) is then subtracted (`:125-126`).
6. Money type comes from our transaction row; currency comes from the callback.
7. Language: Kvitum uses `uk` for Ukrainian, and the fallback for any unsupported language is `uk` (not `en`) (`KvitumPp.cpp:367-368`).
8. The success response must be exactly the plain text `OK` (`DepositAPI.cpp:1115-1116`).
9. `callback_rejected_url` is the same endpoint as `callback_url`; the status field tells them apart.
10. Lookup is by our uuid (`shop_order_id`); Kvitum's own `payment_id` is never stored in a column (only inside the raw `response` JSON).
11. `X-Real-Ip` is required (unless ip_data is unconfigured) but never sent to Kvitum.
12. Fee math: `ceil(x/(1-r) − x)` on the UAH-converted amount (`BasePp.cpp:61-67`).

---

## 8. Bugs and smells

| # | Location | What is wrong | Impact |
|---|---|---|---|
| 1 | `KvitumPp.cpp:357-358` | **Test-key backdoor in production code**: if the callback contains `is_test=true`, the signature is checked against the literal `"DummySecretKey"`. Anyone can forge a valid callback. | **Critical.** A player can take the `transaction_uuid` of their own pending deposit (returned to them by `/public/deposit`) and POST `status=success`, any `client_price`, `ps_currency=980`, `is_test=true` and a matching sign → we credit an **amount the attacker chooses**. Works even though Kvitum is archived (no active check, #13). Exists only to serve the disabled api test (`KvitumPpTests.cpp:76-80`). |
| 2 | `KvitumPp.cpp:43-56` | The transaction lookup does not filter by `payment_provider_id` or by deposit type. | Together with #1, a forged Kvitum callback can complete a deposit created for **any** provider. |
| 3 | `KvitumPp.cpp:76` | `lexical_cast<money_t>(lexical_cast<double>(client_price) * 100)`: boost `lexical_cast` from a non-integral double to an integer **throws** (e.g. `456.29*100 = 45628.999…`). | Any callback whose `client_price` has kopecks that don't convert to an exact double → HTTP 500 on every retry; the deposit is never credited. Use decimal parsing. |
| 4 | `KvitumPp.cpp:66-69` | The only duplicate guard is "latest row type ≠ Approved"; no lock and no unique key. | Concurrent duplicate `success` callbacks can double-credit. A `success` after a `decline` credits (maybe intended, but undocumented). |
| 5 | `KvitumPp.cpp:126` | `delta = paid − fee` with no lower bound. | If the payer lowers the amount below the fee, delta < 0 → `depositApproveByPaymentProvider` throws `logic_error` (`BalanceController.cpp:1037-1040`) → 500 forever. |
| 6 | `DepositAPI.cpp:1121` + `KvitumPp.cpp:457,460` | The body is URL-decoded **before** splitting on `&`/`=`, and the signature string is decoded **again**; `+`→space happens after decoding. | Values containing encoded `&`, `=`, `%` or a literal `+` (sent as `%2B`) are split wrongly or decoded twice → signature mismatch (400) or a `uri_exception` (500). The stored response keeps `+` instead of spaces. Port: parse the form correctly (split, then decode each value, `+` = space) and sign the decoded values. |
| 7 | `KvitumPp.cpp:456` | `pop_back()` on an empty string when no whitelisted field is present. | Undefined behaviour on a malformed callback that has only `sign`. |
| 8 | `KvitumPp.cpp:58-65` | The transaction is looked up before the signature is checked. | Unauthenticated oracle: "No transaction found" vs "Signature check failed" tells whether a uuid exists. |
| 9 | `KvitumPp.cpp:139,191` | `externalTransactionId` is set to **our own uuid**; Kvitum's `payment_id` is not stored. | Reconciliation with Kvitum reports needs JSON digging into `response`. |
| 10 | `KvitumPp.cpp:284-296` | Query values are not URL-encoded; only 4 params are signed. | A URL with `&`/`?` in a setting breaks the link; the player can edit `callback_url`, `success_url`, `customer_id`, `lang` in the browser. |
| 11 | `KvitumPp.cpp:68`, `DepositAPI.cpp:1162-1165` | Duplicate callbacks (`already finished`) get **HTTP 400**, not `OK`. | Kvitum may keep retrying a callback that has already been processed. |
| 12 | `swagger.yaml:6152-6153` vs `DepositAPI.cpp:1121` | Our spec says `multipart/form-data`; the server parses a URL-encoded body. The only test is `DISABLED_` (`KvitumPpTests.cpp:8`). | The path has no automated test; a multipart body would never parse. |
| 13 | `DepositAPI.cpp:314-511`, `BalanceController.cpp:3316-3325` | The deposit path never checks `payment_provider.active` / `archived_at`. Kvitum was archived in `V1.284…sql:5-7`. | Kvitum deposits can still be started by calling `/public/deposit` with `payment_provider_id = 10`. |
| 14 | `KvitumPp.cpp:118-123` | A conversion failure in the callback writes a `DepositCurrencyConversionFailed` row and returns 500. | Every Kvitum retry adds another failure row; the deposit stays pending. |
| 15 | `KvitumPp.cpp:128-130` | Any status other than `success` is a decline (no list of known statuses). | If Kvitum sends intermediate statuses, the player gets a "declined" notification, and then possibly a credit. |
| 16 | `KvitumPp.cpp:126,139,186` | `result.front().fee.value()` reads the fee of the **latest** row; if that row is a conversion-failure row (fee NULL), the value is undefined in intent (sqlpp11 `value()` on NULL). | Wrong or zero fee subtracted, or an exception, after a failed callback attempt. |
| 17 | `KvitumPp.cpp:360` | Signature compared with `==`. | Not constant-time (minor). |
| 18 | `KvitumPp.cpp:367-368` | `*it != "ua"` only matters if the config contains `"ua"`; Kvitum codes and app codes are mixed. | Confusing; a port should map app → Kvitum codes explicitly. |
| 19 | `KvitumPp.cpp:225-258`, `82-115` | `depositCurrencyConversionFail` lambda copy-pasted (also in every other provider). | Port: one helper. |
| 20 | `KvitumPp.cpp:388-404` | Hand-written ISO-4217 tables duplicated in MonoFop (`MonoFopPp.cpp:646-678`). | Port: one currency-code type. |

---

## 9. Draft typed contract (for YAML specs)

There is no outbound REST operation. Two shapes: one we produce (a redirect URL) and one we consume (a callback).

```yaml
provider: kvitum
base_url_setting: payments.kvitum.deposit_base_url

enums:
  KvitumCurrencyCode:      # ISO 4217 numeric, sent and received as decimal strings
    UAH: 980
    USD: 840
    EUR: 978
  KvitumPageLanguage: [uk, ru, en, pl]          # per code comment KvitumPp.cpp:289
  KvitumCallbackStatus:                          # only "success" is distinguished by our code
    success: approved
    "*": declined
  KvitumPayway: [card_uah, privatbank_uah]       # observed values; informational

operations:
  - name: buildPaymentPageUrl       # browser redirect, GET, built by us, not called by us
    method: GET
    path: /{lang}/pay
    query:
      amount:                { type: i64,  unit: whole major units (UAH), rounded up }
      currency:              { type: KvitumCurrencyCode }
      shop_id:               { type: u16 }
      sign:                  { type: string, format: hex-lower-64 }
      shop_order_id:         { type: string, format: uuid }     # our transaction uuid
      failed_url:            { type: string, format: url }
      success_url:           { type: string, format: url }
      customer_id:           { type: u64 }                   # our player id
      callback_url:          { type: string, format: url }
      callback_rejected_url: { type: string, format: url }
    signature:
      algorithm: sha256-hex-lower
      input: "{amount}:{currency}:{shop_id}:{shop_order_id}{secret_key}"

callbacks:
  - name: depositCallback
    method: POST
    path: /public/kvitum/deposit_webhook       # our route
    content_type: application/x-www-form-urlencoded
    request:                                    # every field is a string on the wire
      sign:                  { type: string, format: hex-lower-64, required: true }
      shop_order_id:         { type: string, format: uuid, required: true }
      status:                { type: string, required: true }   # KvitumCallbackStatus
      client_price:          { type: decimal-string, required: true }  # e.g. "332.0"
      ps_currency:           { type: KvitumCurrencyCode, required: true }
      shop_amount:           { type: decimal-string }
      shop_currency:         { type: KvitumCurrencyCode }
      shop_refund:           { type: decimal-string }
      shop_id:               { type: string }
      payment_id:            { type: string }
      payway:                { type: string }
      payer_account:         { type: string }
      ps_data:               { type: string }   # JSON text, e.g. "{}"
      created:               { type: string, format: "YYYY-MM-DD HH:MM:SS" }
      processed:             { type: string, format: "YYYY-MM-DD HH:MM:SS" }
      customer_id:           { type: string }
      description:           { type: string }
      ip_address:            { type: string }
      is_overwritten:        { type: string }   # "true"/"false"
      lang:                  { type: string }
      failed_url:            { type: string }
      success_url:           { type: string }
      callback_url:          { type: string }
      callback_rejected_url: { type: string }
    signature:
      algorithm: sha256-hex-lower
      fields: [callback_rejected_url, callback_url, client_price, created, customer_id,
               description, failed_url, ip_address, is_overwritten, lang, payer_account,
               payment_id, payway, processed, ps_currency, ps_data, shop_amount,
               shop_currency, shop_id, shop_order_id, shop_refund, status, success_url]
      rule: "join(non-empty, non-'null' form-decoded values in field-name order, ':') + secret_key"
    response:
      success: { status: 200, content_type: text/plain, body: "OK" }
```
