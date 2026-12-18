# MonoFop / CastaPay (`MonoFopPp`) — source notes

Source of truth: `services/account_service` at branch `feature/double-entry-ledger` (HEAD `b43f483e4`).
Paths below are relative to `services/account_service/`. Short names used in citations:

| Short name | Path |
|---|---|
| `MonoFopPp.h` | `api/include/api/endpoints/deposit/MonoFopPp.h` |
| `MonoFopPp.cpp` | `api/src/api/endpoints/deposit/MonoFopPp.cpp` |
| `DepositAPI.cpp` | `api/src/api/endpoints/deposit/DepositAPI.cpp` |
| `AccountAPI.cpp` | `api/src/api/AccountAPI.cpp` |
| `OpenSSLTools.cpp` | `api/src/api/OpenSSLTools.cpp` |
| `BasePp.cpp` | `api/src/api/endpoints/deposit/BasePp.cpp` |
| `ExchangeCalculator.cpp` | `api/src/api/endpoints/deposit/ExchangeCalculator.cpp` |
| `BalanceController.cpp` | `api/src/api/endpoints/balance/BalanceController.cpp` |
| `Settings.cpp` | `api/src/api/Settings.cpp` |
| `config.template` | `api/config/config.local.template` |
| `defaults.py` | `scripts/set_default_env_variables.py` |

Summary: "MonoFop" is Monobank's merchant acquiring ("Plata by mono") on a FOP (Ukrainian sole
proprietor) merchant account, reached through an **intermediary** we call CastaPay: a PHP endpoint
(default `https://castagpt.com/api/MonobankProcessor.php`) that creates the Monobank invoice for us.
Two outbound parties:

- **CastaPay intermediary** — create a deposit link (form POST, no auth). This is the live path.
- **Monobank merchant API** (`https://api.monobank.ua/api/merchant`) — fetch the public key on every webhook
  (live path), and create an invoice directly (`requestDepositDirect`, **dead code**).

Monobank calls our webhook directly with an `X-Sign` ECDSA signature. Deposits only. The provider is
archived in the DB (`V1.267`), but the deposit path does not check that.

---

## 1. Identity

| Item | Value | Where |
|---|---|---|
| Enum | `engine::api::PaymentProvider::MonoFop = 11` | `api/engine/include/engine/api/PaymentProvider.h:22` |
| Name string | `"MonoFop"` | `api/engine/src/PaymentProvider.cpp:35,65` |
| `payment_provider.id` | `11`, `'MonoFop'`, `currency = 3` (USD), `deposit_fee_ratio = 0.02` | `api/migrations/V1.245__add_casta_pay_payment_provider_and_new_currencies.sql:1-2` |
| Hints | `(pp 11, USD)`: deposit 100–50000, default 100, hints `[100,200,500,1000,2000,5000]`, no withdrawal | `V1.245…sql:4-20` |
| Later | default_deposit 500 (`V1.261__change_withdrawal_steps_and_default_deposits.sql:5-7`); **active = 0, archived** (`V1.267__change_rebuyin_time_and_disable_castapay.sql:2`) | |
| QA player source | `player_source_type(10, 'MonoFopQA')` | `V1.245…sql:22` |
| Payment method | Card / Apple Pay / Google Pay on the Monobank invoice page (Monobank acquiring). | |
| Currencies | The deposit is requested in the **base real-money currency** (`MonoFopPp.cpp:495`), which must be in the hints table (only USD is). The code maps UAH=980, USD=840, EUR=978 for the direct flow (`MonoFopPp.cpp:646-661`). Comment: Monobank reports the paid amount in UAH whatever the invoice currency (`MonoFopPp.cpp:124-127`). | |
| Deposit | Yes | `MonoFopPp.cpp:439-604` (live), `277-437` (direct, unused), `63-270` (webhook) |
| Withdrawal | No; `requestWithdrawal`, `processWithdrawalWebhook`, `approveWithdrawalByPrm`, `approveDepositByPrm` return `{}` | `MonoFopPp.cpp:53-61`, `272-275`, `606-611` |
| Routes/naming | Webhook route and settings say `casta_pay` (`AccountAPI.cpp:1147`, `config.template:362-373`); the code and enum say `MonoFop`. | |

---

## 2. Outgoing calls

### 2.1 Create deposit link via CastaPay intermediary (live) — `requestDeposit` (`MonoFopPp.cpp:439-604`)

| Aspect | Value | Where |
|---|---|---|
| Method / URL | `POST {payments.casta_pay.deposit_api_address}` = `$POKERCASTA_CASTAPAY_DEPOSIT_API_ADDRESS?is_test=$POKERCASTA_CASTAPAY_IS_TEST` (the query string is part of the setting) | `MonoFopPp.cpp:529,539`, `config.template:372`, `Settings.cpp:525` |
| Headers | `Content-Type: application/x-www-form-urlencoded`. **No auth, no signature.** | `MonoFopPp.cpp:541` |
| TLS | validation disabled | `MonoFopPp.cpp:526-527` |
| Timeout / retries | cpprestsdk default (30 s), blocking `.get()`; no retries | `MonoFopPp.cpp:543` |

Body: `key=value` pairs joined with `&`, values encoded with `web::http::uri::encode_data_string`
(`api/src/api/utils/Utils.cpp:36-39`), keys from a `std::map`, so in **alphabetical order**
(`MonoFopPp.cpp:519-537`):

| Field | Format | Value |
|---|---|---|
| `amount` | decimal string, **2 decimals**, major units of the base currency (e.g. `10.20`) | `format("%.2f", converted/100.0 + fee/100.0)` — no rounding up (`MonoFopPp.cpp:510,520`) |
| `email` | string | player's email (`PlayerData::getEmail`); missing → `InternalError(DepositInsufficientData)` (`MonoFopPp.cpp:512-517,521`) |
| `order_id` | UUID | our transaction uuid (`:522`) |
| `redirect_url` | URL | `payments.casta_pay.mono_fop.result_url` + uuid = `$WEBSITE_ADDRESS/depositresult?order_id=<uuid>` (`:523`, `config.template:369`) |
| `webhook_url` | URL | `payments.casta_pay.mono_fop.deposit_webhook_url` = `$API_PUBLIC_HOST/public/casta_pay/deposit_webhook` (`:524`, `config.template:367`) |

Amount steps:
1. `X-Real-Ip` check (`MonoFopPp.cpp:445-448`), same rule as other providers; the IP is not sent.
2. Provider currencies (hints) must contain the base currency (`:489-499`).
3. `converted = fromBaseCurToPaymentCur(requested, base)` → identity for base input (`:501-506`).
4. `fee = calculateFee(converted, deposit, MonoFop)` = `ceil(x/(1−0.02) − x)` cents (`:508`, `BasePp.cpp:61-67`).
5. `amount = converted/100 + fee/100`, printed `%.2f`.

Example: 1000 cents → fee = ceil(1020.408 − 1000) = 21 → `amount=10.21`.

Response (JSON, `MonoFopPp.cpp:552-561`):

| Field | Type | Used |
|---|---|---|
| `status` | bool | must be `true`, else `ApiException` (`:553-559`) |
| `data` | string | the payment page URL returned to the player (`:561`) |

Non-200 → `ApiException` with the body (`:544-550`). Non-JSON → `parse_error`. Both are caught by
`DepositAPI.cpp:512-536` → `DepositLinkGenerationByPaymentProviderFailed` row, HTTP 500.

Our client response: `{"url": data, "transaction_uuid": uuid}` (`MonoFopPp.cpp:603`).

What CastaPay does with Monobank is not in our code. From the webhook parsing we infer it creates a
Monobank invoice whose `merchantPaymInfo.destination` ends with `" <our uuid>"` (the default
`deposit_description` is `CastaGPT tokens`, `defaults.py:145`) and whose `webhookUrl` is ours.

### 2.2 Fetch Monobank public key — `getApiPublicKey` (`MonoFopPp.cpp:620-643`), called on **every** webhook

| Aspect | Value |
|---|---|
| Method / URL | `GET {payments.casta_pay.mono_fop.public_key_url}` = `$POKERCASTA_CASTAPAY_MONO_FOP_MERCHANT_API_BASE_URL/pubkey` (default base `https://api.monobank.ua/api/merchant`) (`config.template:368`, `defaults.py:144`) |
| Headers | `Content-Type: application/json` (on a GET), `X-Token: <payments.casta_pay.mono_fop.secret_key>` (Monobank merchant token, secret) (`:628-629`) |
| TLS | validation disabled (`:622-623`) |
| Response | JSON `{"key": "<base64 of a PEM public key>"}` (`:639-640`) |
| Errors | non-200 → `ApiException` → webhook answers 500 (`:632-637`) |
| Caching | none |

### 2.3 Create invoice directly at Monobank — `requestDepositDirect` (`MonoFopPp.cpp:277-437`) — **unused**

No call site exists (only declared in `MonoFopPp.h:21-25` and defined). Documented for completeness; it would not work as written (Bugs #9, #10).

| Aspect | Value |
|---|---|
| Method / URL | `POST {payments.casta_pay.mono_fop.create_invoice_url}` = `…/api/merchant/invoice/create` (`:374,376`, `config.template:364`) |
| Headers | `Content-Type: application/json`, `X-Token: <secret_key>` (`:378-379`) |
| Body | `amount` (int64, **minor units**; for UAH `ceil(major)*100`, else `(major*100)` truncated) (`:348-353`), `ccy` (ISO-4217 numeric int) (`:354`), `redirectUrl` = result_url + uuid (`:355`), `webhookUrl` (`:356`), `merchantPaymInfo` = `{basketOrder: [{name: deposit_description, qty: 1, sum: amount, code: deposit_item_code}], reference: <our uuid>, destination: deposit_description}` (`:358-369`) |
| Response | `invoiceId` (string), `getPageUrl` (string) (`:389-391`) |
| Stored | link row with `externalTransactionId = invoiceId`, request/response JSON (`:411-434`) |
| Returns | `{"url": pageUrl}` without `transaction_uuid` (`:436`) |

---

## 3. Incoming webhook (from Monobank)

### 3.1 Route

- `POST /public/casta_pay/deposit_webhook`, `OrderedBodyValidator`: the body is parsed into an **insertion-ordered** `ordered_json_t`; not JSON → 400 (`AccountAPI.cpp:1147`, `AccountAPI.cpp:538-551`).
- Handler `AccountAPI::processCastaPayMonoFopDepositWebhook` (`DepositAPI.cpp:1316-1383`) → `MonoFopPp::processDepositWebhook` (`MonoFopPp.cpp:63-270`).

### 3.2 Payload (Monobank invoice status object)

Fields our code reads:

| Field | Type | Use |
|---|---|---|
| `destination` | string | our uuid = substring after the **last space** (`MonoFopPp.cpp:66-67`) |
| `status` | string | mapping in 3.5 (`:111-112`) |
| `invoiceId` | string | stored as `externalTransactionId` (`:179`) |
| `reference` | string | would carry our uuid in the direct flow; commented out (`:69-70`) |

Everything else Monobank sends (`amount`, `ccy`, `finalAmount`, `createdDate`, `modifiedDate`, `paymentInfo`, …) is ignored, but stored in `transaction.response`.

Header: `X-Sign` — base64 of a DER ECDSA signature.

### 3.3 Processing order (`MonoFopPp.cpp:63-270`)

1. `uuid = destination.substr(destination.find_last_of(' ') + 1)` (no space → whole string) (`:66-67`).
2. One query: the latest `transaction` row with that uuid (id DESC LIMIT 1) plus a scalar subquery `a` = `amount` of the row with that uuid and type `DepositRequestedByPlayer` (1) (`:72-92`). No row, or `a` NULL → 400 `"No transaction found by uuid: …"` (`:94-97`). No provider filter.
3. `X-Sign` header missing → 400 (`:99-103`).
4. Verify the signature (3.4) → fail → 400 `"Signature check failed"` (`:105-109`).
5. Map `status` (3.5) and check the allowed transition from the latest row type (3.6). Disallowed → 400 `"incorrect transaction order from <prev> to DepositWebhookApprovedByPaymentProvider: <uuid>"` (the message always names Approved) (`:114-122`).
6. `actualPaidFunds = {row.moneyType, row.currency}, a` — **the amount the player requested** (type 1 row), not what Monobank reports. Reason in the comment: Monobank reports UAH, our rate differs from theirs, so we credit the requested amount (`:124-130`).
7. Convert to base (identity normally); failure → `DepositCurrencyConversionFailed` row, 500 (`:171-177`).
8. Non-success status → insert a row of the mapped type (`:180-209`). Success → payment method upsert + credit (`:211-269`).

### 3.4 Signature verification (`checkSignatures` `MonoFopPp.cpp:613-618`, `OpenSSLTools::verifyEcdsaSecp256k1` `OpenSSLTools.cpp:272-306`)

1. Fetch the public key (2.2): base64 string.
2. `inputData = inputBody.dump()` — the **re-serialized** ordered JSON (compact, keys in received order, nlohmann escaping), **not the raw request bytes**. Comment: Mono requires the body exactly as sent and unsorted (`:615-616`).
3. Base64-decode the key (BIO base64, no newlines) → PEM → `PEM_read_bio_PUBKEY` (`OpenSSLTools.cpp:243-270,274-281`).
4. Base64-decode `X-Sign` → DER signature (`:275`).
5. `EVP_DigestVerify` with SHA-256 over `inputData` (`:283-303`). Despite the name, the curve is whatever the key says.

### 3.5 Status mapping (`monoFopStatusToTransactionType`, `MonoFopPp.cpp:708-728`)

| Monobank `status` | Our type (id) | Reason | Balance effect | Handler |
|---|---|---|---|---|
| `created` | `DepositWebhookAwaitFiatSent` (30) | `DepositQueueByPp` | row only | 200 |
| `processing` | `DepositWebhookAwaitFiatReceived` (31) | `DepositQueueByPp` | row only | 200 |
| `hold` | `DepositWebhookDispute` (32) | `DepositQueueByPp` | row only | 200 |
| `reversed` | `DepositWebhookDispute` (32) (comment: money returned after success, "mostly the same as hold") | `DepositQueueByPp` | row only | 200 |
| `success` | `DepositWebhookApprovedByPaymentProvider` (5) | `DepositApproveByPp` | **credit requested amount** | `notifyBalanceUpdated(DepositApproveByPp, delta)` + `notifyBonusesUpdated`, 200 (`DepositAPI.cpp:1347-1354`) |
| `failure` | `DepositWebhookDeclinedByPaymentProvider` (7) | `DepositDeclineByPp` | row only | `notifyBalanceUpdated(DepositDeclineByPp)`, 200 (`DepositAPI.cpp:1340-1345`) |
| `expired` | `DepositLinkExpired` (28) | `ExpireDepositLink` | row only | 200 (`DepositAPI.cpp:1356-1362`) |
| anything else | `Invalid` (0) | `Invalid` | `updateBalance` throws (`BalanceController.cpp:604-607`) | **500** |

### 3.6 Allowed transitions (`isTrueDepositStatusOrder`, `MonoFopPp.cpp:680-706`)

Checked against the type of the **latest** row for the uuid.

| New type | Allowed only if the previous type is |
|---|---|
| `Invalid` (unknown status), `DepositRequestedByPlayer` | anything |
| `DepositLinkGeneratedByPaymentProvider` | `DepositRequestedByPlayer` |
| `AwaitFiatSent` (`created`) | `DepositLinkGeneratedByPaymentProvider` |
| `AwaitFiatReceived` (`processing`) | `AwaitFiatSent` |
| `Approved` (`success`), `Dispute` (`hold`, `reversed`) | `AwaitFiatReceived` |
| `Declined` (`failure`) | `AwaitFiatSent`, `AwaitFiatReceived`, `Dispute` |
| `DepositLinkExpired` (`expired`) | `DepositLinkGeneratedByPaymentProvider`, `AwaitFiatReceived` |
| anything else | never |

So the only accepted success path is `link → created → processing → success`. This rule doubles as
the duplicate guard: a repeated status is rejected with 400.

### 3.7 Response we return

| Case | HTTP | Body |
|---|---|---|
| Known status, accepted | 200 | empty (`ResponseUtils.cpp:67-76`) |
| `BadRequestException` (unknown uuid, no `X-Sign`, bad signature, wrong order) | 400 | JSON string |
| Unknown status, public-key fetch failure, conversion failure, DB error | 500 | `{"error":{"code":0,"description":"internal error"}}` |

---

## 4. Polling

None. No status query to CastaPay or Monobank; no expiry job (expiry only via Monobank's `expired` webhook).

---

## 5. Balance / DB effects

| Step | Type (id) | amount | fee | externalTransactionId | request | response | Balance | Where |
|---|---|---|---|---|---|---|---|---|
| Player request (generic) | 1 | requested base funds | — | — | client body | — | — | `DepositAPI.cpp:383-391` |
| Conversion failure (live) | 8 | failed funds | — | — | client body | error | — | `MonoFopPp.cpp:454-487` |
| Provider threw (generic) | 4 | requested | — | — | client body | exception text | — | `DepositAPI.cpp:512-536` |
| Link generated (live) | 3 | base funds (excl. fee) | fee in base cents | **NULL** (Monobank invoiceId is unknown at this point) | URL-encoded form body sent to CastaPay | CastaPay response JSON | — | `MonoFopPp.cpp:563-601` |
| Webhook, non-success | 30/31/32/7/28 | requested amount (from row 1) | latest row's fee | `invoiceId` | — | webhook JSON (`dump()` of ordered body) | — | `MonoFopPp.cpp:180-208` |
| Webhook `success` | 5 | requested amount | latest row's fee | `invoiceId` | — | webhook JSON | **+requested amount** | `MonoFopPp.cpp:243-265` |

Approval effects as for every provider (`BalanceController.cpp:1031-1094`): deposit bonus, deposit-limit usage, `balance`, `transaction`, `balance_audit`. Before it, `player_payment_method` lookup-or-insert `(player, 11, data = "")` (`MonoFopPp.cpp:211-241`).

The fee is recorded but neither added to nor subtracted from the credit: the player is credited exactly the requested amount.

---

## 6. Settings

`payments.casta_pay.*` (`Settings.cpp:518-525`, `config.template:362-373`):

| Key | Env var | Meaning |
|---|---|---|
| `deposit_api_address` | `POKERCASTA_CASTAPAY_DEPOSIT_API_ADDRESS` + `?is_test=` + `POKERCASTA_CASTAPAY_IS_TEST` | CastaPay intermediary URL including the test flag |
| `mono_fop.create_invoice_url` | `POKERCASTA_CASTAPAY_MONO_FOP_MERCHANT_API_BASE_URL` + `/invoice/create` | Monobank create-invoice (direct flow, unused) |
| `mono_fop.public_key_url` | same base + `/pubkey` | Monobank public key for `X-Sign` |
| `mono_fop.secret_key` | `POKERCASTA_CASTAPAY_MONO_FOP_SECRET_KEY` | **secret**: Monobank merchant token, sent as `X-Token` |
| `mono_fop.deposit_description` | `POKERCASTA_CASTAPAY_MONO_FOP_DEPOSIT_DESCRIPTION` | basket item name / destination (direct flow) |
| `mono_fop.deposit_item_code` | `POKERCASTA_CASTAPAY_MONO_FOP_DEPOSIT_ITEM_CODE` | basket item code (direct flow) |
| `mono_fop.deposit_webhook_url` | `API_PUBLIC_HOST` + `/public/casta_pay/deposit_webhook` | sent as `webhook_url` / `webhookUrl` |
| `mono_fop.result_url` | `WEBSITE_ADDRESS` + `/depositresult?order_id=` | prefix; our uuid is appended |

Also: `payments.general.real_money_currency`, `ip_data.api_key`; DB `payment_provider.deposit_fee_ratio` (0.02).

---

## 7. Nuances

1. Two different parties: the link comes from CastaPay (form POST, `%.2f` amount in the base currency, no auth); the webhook comes from Monobank (JSON, `X-Sign`).
2. Correlation: our uuid travels as `order_id` to CastaPay and comes back as the **last space-separated token of `destination`**. In the direct flow it would be `merchantPaymInfo.reference`.
3. Signature input is the JSON **re-serialized** in received key order (`ordered_json_t`). A port must verify the **raw body bytes** instead (see Bugs #1).
4. The public key is fetched with the merchant token on every webhook; Monobank recommends caching it and refetching only when verification fails.
5. Credit = the requested amount (type 1 row), on purpose; Monobank's `amount`/`finalAmount` (UAH) are ignored.
6. The fee is charged to the payer (the `amount` sent includes it) but never subtracted from the credit.
7. The amount is not rounded up (unlike Kvitum/P2Pay); in the direct flow, UAH is rounded up to whole hryvnias, other currencies truncated.
8. Strict state machine (3.6) is also the idempotency mechanism.
9. Form keys are sent in alphabetical order (`std::map`).
10. `is_test` for CastaPay is part of the configured URL, not a field.

---

## 8. Bugs and smells

| # | Location | What is wrong | Impact |
|---|---|---|---|
| 1 | `MonoFopPp.cpp:617` | Verifies `inputBody.dump()` (nlohmann re-serialization), not the raw body. | Any difference in escaping (e.g. `А` vs raw UTF-8 Cyrillic in `destination`, `\/`), spacing or number format → valid webhooks fail with 400. |
| 2 | `MonoFopPp.cpp:620-643` | Public key fetched synchronously on every webhook; no cache; TLS validation off while sending the merchant token. | Monobank API outage → every webhook 500; extra latency; with validation off, a MITM can steal the `X-Token` merchant token. |
| 3 | `MonoFopPp.cpp:680-706` | Transition table too strict. `success` right after `created` (no `processing`) is rejected; `expired` after `created` is rejected; `failure` straight after the link is rejected; `hold → success` is rejected; `reversed` after `success` is rejected. | Paid deposits can be rejected (400) and never credited if Monobank skips or reorders statuses (Monobank documents out-of-order delivery and provides `modifiedDate` for ordering, which we ignore). Refunds after success are never recorded, and the balance is never debited. |
| 4 | `MonoFopPp.cpp:684-686`, `721-725` | An unknown status maps to `Invalid`, which passes the order check; `updateBalance` then throws (`BalanceController.cpp:604-607`). | 500 and endless Monobank retries for any new status value. |
| 5 | `MonoFopPp.cpp:118-121` | The error text always says "to DepositWebhookApprovedByPaymentProvider". | Misleading logs. |
| 6 | `MonoFopPp.cpp:128-130` | Credits the requested amount whatever Monobank says was paid. | If the paid amount differs (partial payment, a different invoice), we credit the wrong amount. |
| 7 | `MonoFopPp.cpp:72-97` | No provider or type filter on the uuid lookup; the lookup happens before the signature check. | Existence oracle; a signed webhook could touch another provider's transaction if `destination` carried its uuid. |
| 8 | `MonoFopPp.cpp:66-67` | uuid parsed as the text after the last space of free text set by a third party. | Fragile coupling to CastaPay's formatting. |
| 9 | `MonoFopPp.cpp:339` | Direct flow: `if (convertedFunds.first.has_value())` is inverted — it fails exactly when conversion **succeeds**. | `requestDepositDirect` always throws (dead code anyway). |
| 10 | `MonoFopPp.cpp:405` | Direct flow: calls `baseCurrFeeFunds.first.value()` inside the branch where it has no value. | `bad_optional_access`. |
| 11 | `MonoFopPp.cpp:349-350`, `436` | Direct flow: non-UAH amount truncated by `static_cast`; returns no `transaction_uuid`. | Wrong cents; broken client response. |
| 12 | `MonoFopPp.cpp:529-541` | The CastaPay call is unauthenticated (no key, no signature) and sends the player's email to a third party. | Anyone who knows the URL can create invoices there; PII leaves the platform. |
| 13 | `MonoFopPp.cpp:556-558` | On `status:false`, the error body is read with `extract_utf8string` after `extract_string` already consumed it. | Empty error detail in logs. |
| 14 | `MonoFopPp.cpp:663-678` | `monoFopCurrencyCodeToCurrency` is unused, and its table and error text say "Kvitum" (copy-paste). | Dead code. |
| 15 | `config.template:372` vs `defaults.py:148` | The template reads `$ENV{POKERCASTA_CASTAPAY_DEPOSIT_API_ADDRESS}`, the defaults script defines `POKERCASTA_CASTAPAY_DEPOSIT_ADDRESS`. | A fresh environment gets an empty CastaPay URL. |
| 16 | `DepositAPI.cpp:314-511` | No `active`/`archived_at` check; MonoFop is archived (`V1.267`). | MonoFop deposits can still be started with `payment_provider_id = 11`. |
| 17 | `MonoFopPp.cpp:512-517` | Missing email raises `DepositInsufficientData` inside the provider, but the generic catch (`DepositAPI.cpp:510-539`) turns it into `DepositPreparationFailed`. | The client sees a generic 500 instead of a specific error. |
| 18 | `MonoFopPp.cpp:136-169`, `291-324`, `454-487` | Conversion-failure lambda duplicated three times in this file. | Port: one helper. |
| 19 | `MonoFopPp.cpp:628` | `Content-Type: application/json` on a GET without a body. | Noise. |

---

## 9. Draft typed contracts

```yaml
# ---------- CastaPay intermediary (live) ----------
provider: castapay
base_url_setting: payments.casta_pay.deposit_api_address   # full URL incl. ?is_test=0|1
operations:
  - name: createDepositLink
    method: POST
    path: ""                                  # the setting is the full endpoint
    body: form::CastaPayCreateDeposit         # application/x-www-form-urlencoded
    responses:
      200: json::CastaPayCreateDepositResult
models:
  CastaPayCreateDeposit:                      # keys sent in this (alphabetical) order
    amount:       { type: string, pattern: '^[0-9]+\.[0-9]{2}$' }   # major units, base currency
    email:        { type: string }
    order_id:     { type: string, format: uuid }                     # our transaction uuid
    redirect_url: { type: string, format: url }
    webhook_url:  { type: string, format: url }
  CastaPayCreateDepositResult:
    status: { type: bool }
    data:   { type: string, format: url }     # payment page

# ---------- Monobank merchant API ----------
provider: monobank
base_url_setting: POKERCASTA_CASTAPAY_MONO_FOP_MERCHANT_API_BASE_URL  # .../api/merchant
headers:
  X-Token: { type: string, secret: true }     # payments.casta_pay.mono_fop.secret_key
enums:
  MonoCurrency:   { type: integer_enum, values: { UAH: 980, USD: 840, EUR: 978 } }
  MonoInvoiceStatus:
    type: string_enum
    values: [created, processing, hold, success, failure, reversed, expired]
operations:
  - name: getPublicKey
    method: GET
    path: /pubkey
    responses:
      200: json::MonoPublicKey
  - name: createInvoice                       # used only by dead code today
    method: POST
    path: /invoice/create
    body: json::MonoCreateInvoice
    responses:
      200: json::MonoInvoiceCreated
models:
  MonoPublicKey:
    key: { type: string, format: base64 }     # base64 of a PEM SPKI
  MonoCreateInvoice:
    amount:          { type: i64 }            # minor units
    ccy:             { type: MonoCurrency }
    redirectUrl:     { type: string, format: url }
    webhookUrl:      { type: string, format: url }
    merchantPaymInfo: { type: MonoMerchantPaymInfo }
  MonoMerchantPaymInfo:
    reference:   { type: string }             # our uuid
    destination: { type: string }
    basketOrder: { type: array<MonoBasketItem> }
  MonoBasketItem:
    name: { type: string }
    qty:  { type: i64 }
    sum:  { type: i64 }                       # minor units
    code: { type: string }
  MonoInvoiceCreated:
    invoiceId: { type: string }
    pageUrl:   { type: string, format: url }

callbacks:
  - name: invoiceStatusWebhook
    method: POST
    path: /public/casta_pay/deposit_webhook    # our route
    headers:
      X-Sign: { type: string, format: base64 } # DER ECDSA, SHA-256 over the raw body
    body: json::MonoInvoiceStatus
    response: { 200: none }
  MonoInvoiceStatus:                           # fields we read; Monobank sends more
    invoiceId:   { type: string }
    status:      { type: MonoInvoiceStatus }
    destination: { type: optional<string> }    # "<description> <our uuid>"
    reference:   { type: optional<string> }    # our uuid in the direct flow
    amount:      { type: optional<i64> }       # minor units, UAH (ignored today)
    ccy:         { type: optional<MonoCurrency> }
    modifiedDate: { type: optional<string> }   # ISO timestamp, for ordering (ignored today)
```
