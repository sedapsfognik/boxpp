# P2Pay (`P2PayPp`) — source notes

Source of truth: `services/account_service` at branch `feature/double-entry-ledger` (HEAD `b43f483e4`).
Paths below are relative to `services/account_service/`. Short names used in citations:

| Short name | Path |
|---|---|
| `P2PayPp.h` | `api/include/api/endpoints/deposit/P2PayPp.h` |
| `P2PayPp.cpp` | `api/src/api/endpoints/deposit/P2PayPp.cpp` |
| `DepositAPI.cpp` | `api/src/api/endpoints/deposit/DepositAPI.cpp` |
| `AccountAPI.cpp` | `api/src/api/AccountAPI.cpp` |
| `BasePp.cpp` | `api/src/api/endpoints/deposit/BasePp.cpp` |
| `ExchangeCalculator.cpp` | `api/src/api/endpoints/deposit/ExchangeCalculator.cpp` |
| `BalanceController.cpp` | `api/src/api/endpoints/balance/BalanceController.cpp` |
| `Settings.cpp` | `api/src/api/Settings.cpp` |
| `config.template` | `api/config/config.local.template` |
| `defaults.py` | `scripts/set_default_env_variables.py` |
| `swagger.yaml` | `api/swagger.yaml` (our spec; the P2Pay client is **generated from it**) |

Summary: P2Pay is a P2P (person-to-person) fiat-to-crypto exchange widget. We make one JSON POST to
create a "search request", send the player to the returned `paymentUrl`, and receive JSON webhooks
whose `data` string is signed with ECDSA. Deposits only, UAH only. **The webhook signature check
is inverted** (Bugs #1): today any unsigned webhook is accepted.

---

## 1. Identity

| Item | Value | Where |
|---|---|---|
| Enum | `engine::api::PaymentProvider::P2Pay = 9` | `api/engine/include/engine/api/PaymentProvider.h:20` |
| Name string | `"P2Pay"` | `api/engine/src/PaymentProvider.cpp:33,63` |
| `payment_provider.id` | `9`, name `'P2Pay'`, `currency = 6` (UAH) | `api/migrations/V1.166__add_new_payment_provider.sql:18` |
| New transaction types | `30 DepositWebhookAwaitFiatSent`, `31 DepositWebhookAwaitFiatReceived`, `32 DepositWebhookDispute` (added for P2Pay) | `V1.166…sql:22-24`, `api/engine/include/engine/api/TransactionType.h:60-63` |
| QA player source | `player_source_type(7, 'P2PayQA')` | `V1.166…sql:26` |
| Payment method | P2P purchase: the player sells fiat (UAH) and the merchant buys a configured currency (`buy_currency_id`, a P2Pay currency UUID). The payer pays a P2P counterparty off-platform. | `P2PayPp.cpp:126-134` |
| Currencies | Fiat side is always **UAH** (`depositCurrency` hard-coded, `P2PayPp.cpp:103`). Our UAH maps to P2Pay currency id `2484c217-7a56-477e-b533-1c29e5e04269` (`P2PayPp.cpp:203`). | |
| Deposit | Yes | `P2PayPp.cpp:46-199`, `278-445` |
| Withdrawal | No. `requestWithdrawal`, `processWithdrawalWebhook`, `approveWithdrawalByPrm`, `approveDepositByPrm` are stubs returning `{}` (`P2PayPp.cpp:36-44`, `447-457`). The hints table nevertheless has withdrawal limits for P2Pay (see migrations). | |
| Class shape | Derives from `IPaymentProvider` directly (not `BasePp`); calls static `BasePp::calculateFee` | `P2PayPp.h:9`, `P2PayPp.cpp:117` |
| Status | Still **active**: no migration deactivates P2Pay. | |

### Migrations

| Migration | Effect |
|---|---|
| `V1.166__add_new_payment_provider.sql` | Provider 9 (UAH): deposit 900–79000, default 1000, hints `[900,1000,1500,2500,5000]`; withdrawal 500–39000, default 500, hints `[500,1000,2500,5000,10000]`; transaction types 30–32; player source 7. |
| `V1.191__update_default_pp_hints_and_disable_interkassa.sql:8-12` | default 900, hints `[900,1200,1500,2000,2500,5000]`. |
| `V1.207__add_deposit_fee_and_new_deposit_promo_tables.sql:17-19` | `deposit_fee_ratio = 0.08`. |
| `V1.211__create_hints_per_currency_per_payment_provider_table.sql:32` | Hints row `(USD=3, 9)`: deposit 900–79000, default 900, hints `[900,1200,1500,2000,2500,5000]`; withdrawal 500–39000, default 500, hints `[500,1000,2500,5000,10000]`. |
| `V1.245__add_casta_pay_payment_provider_and_new_currencies.sql:32` | `withdrawal_steps = '[500]'` for `(3, 9)`. |
| `V1.249__add_insufficient_payment_provider_hints.sql:4` | Hints row `(9, UAH=6)`: min 50000, max 100000, default 0, hints `[0]`. **This UAH row makes the "UAH supported" check pass** (`P2PayPp.cpp:96-107`). |
| `V1.284__update_p2pay_deposit_hints.sql:1-3` | `(9, USD)`: min 1100, default 1100, hints `[1100,1500,2000,3000,5000,10000]`. |

Limits are in cents of the row's currency (1100 = 11.00 USD).

---

## 2. Outgoing calls

### 2.1 Create search request (`getGeneratedPpTransaction`)

| Aspect | Value | Where |
|---|---|---|
| Client | swagger-codegen cpprest client from our own `swagger.yaml`, operation `getGeneratedPpTransaction` (tag `Deposit`, so it lives on the generated `DepositApi` class) | `swagger.yaml:5746-5774`, `P2PayPp.cpp:120-124,140` |
| Method / path | `POST {deposit_api_address}/api/search-requests` | `swagger.yaml:5746-5747`, `P2PayPp.cpp:121` |
| Base URL | setting `payments.p2_pay.deposit_api_address` = env `POKERCASTA_P2PAY_URL` (default `https://p2pay.io`) | `Settings.cpp:501`, `config.template:345`, `defaults.py:106` |
| Headers | `Content-Type: application/json`, `Accept: application/json` (from swagger `consumes`/`produces`). **No auth header, no API key, no request signature**: the only credential is `merchantId` in the body. | `swagger.yaml:5752-5755` |
| TLS | certificate validation **disabled** (`set_validate_certificates(false)`) | `P2PayPp.cpp:122` |
| Timeout | none set; cpprestsdk default (30 s). Call is blocking (`.get()`) on the request thread. | `P2PayPp.cpp:140` |
| Retries | none | |

Request body (`GeneratedPpTransactionParams`, all fields required, `swagger.yaml:12938-12971`; set at `P2PayPp.cpp:126-134`):

| Field | Type | Value |
|---|---|---|
| `merchantId` | string (UUID) | setting `payments.p2_pay.merchant_id` |
| `internalClientId` | string | `std::to_string(playerId)` |
| `countryId` | string (UUID) | setting `payments.p2_pay.country_id` |
| `buyCurrencyId` | string (UUID) | setting `payments.p2_pay.buy_currency_id` (what the merchant receives) |
| `getSellCurrencyId` | string (UUID) | `currencyToPpCurrencyIdConverter(UAH)` = `2484c217-7a56-477e-b533-1c29e5e04269` (also the fallback for any currency) |
| `amount` | number (double in the spec) | **whole UAH, rounded up**: `ceil(convertedUAHcents/100.0 + feeUAHcents/100.0)` assigned from an `int64` (`P2PayPp.cpp:118,132`) |
| `allowAmountChange` | bool | `false` |
| `webhookUrl` | string (URL) | setting `payments.p2_pay.deposit_webhook_url` = `$API_PUBLIC_HOST/public/p2pay/deposit_webhook` |

Amount steps (same as Kvitum):
1. `X-Real-Ip` must be present unless `ip_data.api_key == "INVALID_IP_DATA_API_KEY"` (`P2PayPp.cpp:52-55`); not sent to P2Pay.
2. Provider currencies from `hints_per_currency_per_payment_provider` must contain UAH (`P2PayPp.cpp:96-107`).
3. `converted = fromBaseCurToPaymentCur(requested, UAH)`; failure → `DepositCurrencyConversionFailed` row + `{"error":…}` (`P2PayPp.cpp:109-114`). UAH uses the fixed `uah_to_usd_rate` setting when present (`ExchangeCalculator.cpp:155-167`).
4. `fee = calculateFee(converted, deposit, P2Pay)` = `ceil(x/(1-0.08) − x)` UAH cents (+ fixed `deposit_fee_funds`) (`P2PayPp.cpp:117`, `BasePp.cpp:61-78`).
5. `amount = ceil(converted/100 + fee/100)` (`P2PayPp.cpp:118`).

Example: 1000 USD cents at 41.50 → 41500 UAH cents; fee = ceil(45108.69 − 41500) = 3609; amount = ceil(415.00 + 36.09) = **452**.

Response (`GeneratedPpTransactionResponse`, `swagger.yaml:13031-13042`):

| Field | Type | Used |
|---|---|---|
| `id` | string (required) | P2Pay search-request id → stored as `externalTransactionId`; later matched against webhook `searchRequestId` (`P2PayPp.cpp:143,184,312`) |
| `paymentUrl` | string | page URL, e.g. `https://p2p-widget2.cc/?searchRequestId=<uuid>` (swagger example) (`P2PayPp.cpp:144`) |

Redirect given to the player: `paymentUrl + "&lang=" + lang` (`P2PayPp.cpp:156`), where `lang` is the
player's app language if it is in setting `available_languages` (default `["ru","uk","kk","uz","ky"]`),
else `"en"` (`P2PayPp.cpp:209-213`, `P2PayPp.h:35`).

Errors: any exception (non-2xx is turned into `ApiException` by the generated client; JSON errors) →
`InternalErrorException(DepositPreparationFailed, "P2Pay deposit error: …")` (`P2PayPp.cpp:146-154`). The
caller then writes a `DepositLinkGenerationByPaymentProviderFailed` row (`DepositAPI.cpp:512-536`).

Our client response: `{"url": redirect, "transaction_uuid": uuid}` (`P2PayPp.cpp:198`).

---

## 3. Incoming webhook

### 3.1 Route

- `POST /public/p2pay/deposit_webhook`, `BodyValidator`: the body must be valid JSON, otherwise 400 `{"error": "..."}` before our code runs (`AccountAPI.cpp:1144`, `AccountAPI.cpp:515-528`).
- Handler `AccountAPI::processP2PayDepositWebhook` (`DepositAPI.cpp:1176-1239`) → `P2PayPp::processDepositWebhook` (`P2PayPp.cpp:278-445`).

### 3.2 Payload

Outer JSON:

| Field | Type | Meaning |
|---|---|---|
| `data` | **string** containing JSON | the signed payload (`P2PayPp.cpp:281`). Read with `value<std::string>`: if P2Pay sends an object here, nlohmann throws `type_error` → 500. |
| `signature` | string, base64 of a DER-encoded ECDSA signature | (`P2PayPp.cpp:280`) |

Inner `data` JSON (only these fields are read):

| Field | Type | Meaning |
|---|---|---|
| `searchRequestId` | string | equals the `id` returned by create (`P2PayPp.cpp:295`) |
| `status` | string | see 3.5 (`P2PayPp.cpp:294`) |

### 3.3 Signature verification (`checkSignature`, `P2PayPp.cpp:215-276`)

Intended algorithm:
1. `digest = SHA256(bytes of the `data` string exactly as received)` (`:222-227`).
2. Base64-decode `signature` with `EVP_DecodeBlock` (`:232-238`), then `d2i_ECDSA_SIG` (DER) (`:241-246`).
3. Load the public key from setting `payments.p2_pay.public_key`, a PEM `-----BEGIN PUBLIC KEY-----` (SubjectPublicKeyInfo, EC) via `PEM_read_bio_EC_PUBKEY` (`:252-267`). The default key in `defaults.py:105` is an EC key on curve **secp192r1 (P-192)** (OID `1.2.840.10045.3.1.1` in the SPKI).
4. `ECDSA_do_verify(digest, 32, sig, key) == 1` → valid (`:270-275`).
5. Empty public key → false (`:217-220`).

**Call site is inverted** (`P2PayPp.cpp:283-286`): `if (checkSignature(...)) throw BadRequest("failed signature check")`. A valid signature is rejected; an invalid or missing one passes. Since inception (commit `5fc234dda`, 2023-11-07). See Bugs #1.

### 3.4 Processing (`P2PayPp.cpp:278-445`)

1. Signature (inverted, above).
2. `json_t::parse(data)` (`:288`); the `is_discarded()` check (`:289-292`) is dead because `parse` throws on bad input (→ 500).
3. Find the latest `transaction` row with `payment_provider_transaction_id = searchRequestId` (`ORDER BY id DESC LIMIT 1`), reading also `uuid` (`:300-314`). None → 400 `"failed to find transaction by uuid: …"` (`:316-319`). No provider filter.
4. Latest row type is `DepositWebhookApprovedByPaymentProvider` (5) → 400 `"transaction is already finished"` (`:321-324`).
5. Funds = `{RealMoney, row.currency}, row.amount` — **the amount comes from our DB, not from the webhook** (`:326-329`). The latest row is the link row or an intermediate-status row; both carry the base-currency link amount.
6. Map the status and write the row (3.5, section 5).

### 3.5 Status mapping (`P2PayPp.cpp:331-349`)

| P2Pay `status` | Our type (id) | Reason passed | Balance effect | Handler action |
|---|---|---|---|---|
| `DONE` | `DepositWebhookApprovedByPaymentProvider` (5) | `DepositApproveByPp` | **credit** stored amount | `notifyBalanceUpdated(DepositApproveByPp, delta)` + `notifyBonusesUpdated`, 200 (`DepositAPI.cpp:1205-1212`) |
| `AWAIT_FIAT_SENT` | `DepositWebhookAwaitFiatSent` (30) | `DepositDeclineByPp` (row only) | none | 200, no notification (`DepositAPI.cpp:1214-1219`) |
| `AWAIT_FIAT_RECEIVED` | `DepositWebhookAwaitFiatReceived` (31) | `DepositDeclineByPp` (row only) | none | 200, no notification |
| `DISPUTE` | `DepositWebhookDispute` (32) | `DepositDeclineByPp` (row only) | none | 200, no notification |
| anything else | `DepositWebhookDeclinedByPaymentProvider` (7) | `DepositDeclineByPp` | none | `notifyBalanceUpdated(DepositDeclineByPp)`, 200 (`DepositAPI.cpp:1197-1203`) |

The reason `DepositDeclineByPp` for the intermediate statuses is harmless: that reason only saves the row (`BalanceController.cpp:258-290`).

### 3.6 Idempotency / ordering

- Only guard: latest row ≠ type 5. No ordering rules: any status can follow any other, and `DONE` after a decline credits.
- No row lock or unique key: concurrent `DONE` webhooks can double-credit.
- Duplicate `DONE` → 400 (P2Pay may retry).

### 3.7 Response we return

| Case | HTTP | Body |
|---|---|---|
| Handled status | 200 | empty body, `Content-Type: application/json` (`ResponseUtils.cpp:67-76`) |
| `BadRequestException` | 400 | JSON string with the message (`DepositAPI.cpp:1229-1232`) |
| Body not JSON | 400 | `{"error": "..."}` (BodyValidator) |
| Other exception (bad `data`, DB error), or empty result (`DepositAPI.cpp:1184-1187`, unreachable) | 500 | `{"error":{"code":0,"description":"internal error"}}` |

---

## 4. Polling

None. A search request without a webhook stays pending forever (no expiry).

---

## 5. Balance / DB effects

Table `transaction` via `BalanceController::updateBalance` (positional `TransactionParams`: type, fee, countryTax, provider, playerPaymentMethodId, uuid, externalTransactionId, request, response, …).

| Step | Type (id) | amount | fee | externalTransactionId | request | response | Balance | Where |
|---|---|---|---|---|---|---|---|---|
| Player request (generic) | 1 `DepositRequestedByPlayer` | requested base funds | — | — | client body | — | — | `DepositAPI.cpp:383-391` |
| Conversion failure | 8 | failed funds | — | — | client body | error | — | `P2PayPp.cpp:61-94` |
| Provider call threw (generic) | 4 | requested | — | — | client body | exception text | — | `DepositAPI.cpp:512-536` |
| Link generated | 3 | `fromPaymentCurToBaseCur(convertedUAH)` (round trip UAH→base, may differ from the request by 1 cent) | fee in **base cents** | P2Pay `id` | request JSON sent to P2Pay | P2Pay response JSON | — | `P2PayPp.cpp:158-196` |
| Intermediate or declined webhook | 30/31/32/7 | latest row's amount | row.fee | `searchRequestId` | — | **whole outer webhook body** | — | `P2PayPp.cpp:351-373` |
| `DONE` | 5 | latest row's amount | row.fee | `searchRequestId` | — | outer webhook body | **+amount** | `P2PayPp.cpp:417-439` |

Approval (`BalanceController.cpp:1031-1094`): deposit bonus, deposit-limit usage, `balance` += amount, `transaction` row, `balance_audit`. Before it, `player_payment_method` lookup-or-insert `(player, 9, data = "")` (`P2PayPp.cpp:380-415`, errors swallowed).

The fee is **not** subtracted at approval (unlike Kvitum): the stored amount already excludes the fee; the comment at `P2PayPp.cpp:326-327` says so.

After the link: `notifyBalanceUpdated(DepositLinkGenerationByPp)` (`DepositAPI.cpp:220-230`).

---

## 6. Settings (`payments.p2_pay.*`)

| Key | Env var | Meaning | Where |
|---|---|---|---|
| `deposit_api_address` | `POKERCASTA_P2PAY_URL` | API base URL | `Settings.cpp:501`, `config.template:345` |
| `deposit_webhook_url` | `API_PUBLIC_HOST` + `/public/p2pay/deposit_webhook` | sent as `webhookUrl` | `Settings.cpp:500`, `config.template:346` |
| `buy_currency_id` | `POKERCASTA_P2PAY_BUY_CURRENCY_ID` | P2Pay currency UUID we buy | `Settings.cpp:502`, `config.template:347` |
| `country_id` | `POKERCASTA_P2PAY_COUNTRY_ID` | P2Pay country UUID | `Settings.cpp:503`, `config.template:348` |
| `merchant_id` | `POKERCASTA_P2PAY_MERCHANT_ID` | our merchant UUID; the only credential on the create call (treat as secret) | `Settings.cpp:504`, `config.template:349` |
| `public_key` | `POKERCASTA_P2PAY_PUBLIC_KEY` | PEM EC public key to verify webhook signatures | `Settings.cpp:505`, `config.template:350` |
| `available_languages` | `POKERCASTA_P2PAY_AVAILABLE_LANGUAGES` | JSON array of widget languages | `Settings.cpp:506`, `config.template:351` |

Also: `payments.general.real_money_currency`, `uah_to_usd_rate`, `ip_data.api_key`; DB `payment_provider.deposit_fee_ratio`.

---

## 7. Nuances

1. `amount` is **whole UAH, rounded up**, sent as a JSON number; `allowAmountChange: false`.
2. The fiat currency id is a P2Pay-specific UUID, hard-coded for UAH (`P2PayPp.cpp:203`); `buyCurrencyId` and `countryId` are UUIDs from settings.
3. `paymentUrl` already has a query string; we append `&lang=` (`P2PayPp.cpp:156`). Fallback language is `en`, which is not in the default list.
4. Correlation is by P2Pay's id (`searchRequestId` = create response `id`), **not** by our uuid. Our uuid is never sent to P2Pay; `internalClientId` is the player id.
5. The amount credited on `DONE` is our stored link amount in base currency (the amount the player asked for, excluding the fee, after a UAH round trip). The webhook amount, if any, is ignored.
6. The signature covers the **raw `data` string** (the JSON text inside the string), so it survives our JSON re-parsing of the outer body. Verify against that exact string.
7. ECDSA signature is DER, base64; digest SHA-256; the key is PEM SPKI on P-192 (per the default config).
8. Intermediate statuses `AWAIT_FIAT_SENT`, `AWAIT_FIAT_RECEIVED`, `DISPUTE` each insert a row but do not notify the player.
9. TLS certificate validation is off for the create call.

---

## 8. Bugs and smells

| # | Location | What is wrong | Impact |
|---|---|---|---|
| 1 | `P2PayPp.cpp:283-286` | **Inverted signature check**: `if (checkSignature(...)) throw`. | **Critical.** Any POST with `{"data":"{\"status\":\"DONE\",\"searchRequestId\":\"<id>\"}","signature":"x"}` credits the deposit. The `searchRequestId` is visible to the player in the `paymentUrl` query, so a player can credit any of their own pending deposits **without paying**, and repeat with new deposits at will. Conversely, a genuinely valid P2Pay signature is rejected with 400. If production works today, real signatures must be failing verification (e.g. wrong key), so the check is effectively absent. |
| 2 | `P2PayPp.cpp:300-314` | Lookup by `payment_provider_transaction_id` without filtering by provider or type. | Combined with #1, a forged P2Pay webhook can complete another provider's transaction whose external id matches (including `""`, which GumBallPay can store, `GumBallPayPp.cpp:242`, when `searchRequestId` is missing). |
| 3 | `P2PayPp.cpp:232-247` | `new std::uint8_t[...]` is never freed; `d2i_ECDSA_SIG` advances the pointer, so the original allocation is lost anyway; the early returns leak too. | Memory leak per webhook. |
| 4 | `P2PayPp.cpp:288-292` | `json_t::parse` throws; `is_discarded()` is dead code. | Bad `data` → 500 instead of 400. |
| 5 | `P2PayPp.cpp:321-324` | Duplicate guard only "latest ≠ Approved"; no lock; any status order accepted. | Concurrent `DONE` → double credit; `DONE` after decline credits; duplicates get 400 (retries). |
| 6 | `P2PayPp.cpp:201-207` | Currency converter silently returns the UAH id for any currency. | Wrong currency would be sent silently if the hard-coded UAH ever changed. |
| 7 | `P2PayPp.cpp:328` | `MoneyType::RealMoney` hard-coded instead of the row's money type. | Wrong balance type if a non-real-money deposit ever reaches here. |
| 8 | `P2PayPp.cpp:122` | TLS certificate validation disabled. | MITM on the create call can swap `paymentUrl`. |
| 9 | `P2PayPp.cpp:156` | Assumes `paymentUrl` contains `?`. | Broken URL if P2Pay ever returns one without a query. |
| 10 | `P2PayPp.cpp:215-276` | Deprecated OpenSSL `EC_KEY` / `ECDSA_do_verify` APIs; parameter named `secretKey` is the signature. | Port to `EVP_DigestVerify`. |
| 11 | `P2PayPp.cpp:23` | Unused include of `cryptonite-hmacpp/hmac.h`. | Noise. |
| 12 | `DepositAPI.cpp:1176-1239` | 400 for "already finished". | P2Pay may keep retrying. |
| 13 | `P2PayPp.cpp:120-124,140` | Generated client from our own swagger: the provider's contract lives in our public API spec, mixed with our endpoints. | Move to its own YAML spec in the port. |
| 14 | `P2PayPp.cpp:61-94` | `depositCurrencyConversionFail` lambda duplicated across providers. | Port: one helper. |
| 15 | No expiry | Pending search requests are never expired. | Stale pending rows forever. |

---

## 9. Draft typed contract

```yaml
provider: p2pay
base_url_setting: payments.p2_pay.deposit_api_address

enums:
  P2PayStatus:            # string_enum; values our code distinguishes
    - DONE                # -> approved, credit
    - AWAIT_FIAT_SENT     # -> pending (type 30)
    - AWAIT_FIAT_RECEIVED # -> pending (type 31)
    - DISPUTE             # -> pending (type 32)
    # any other value -> declined (type 7); the full list is not in our code

operations:
  - name: createSearchRequest
    method: POST
    path: /api/search-requests
    body: json::CreateSearchRequest
    headers: none          # no auth
    responses:
      200: json::SearchRequestCreated

models:
  CreateSearchRequest:
    merchantId:        { type: string, format: uuid }
    internalClientId:  { type: string }      # our player id as decimal
    countryId:         { type: string, format: uuid }
    buyCurrencyId:     { type: string, format: uuid }
    sellCurrencyId:    { type: string, format: uuid }   # UAH = 2484c217-7a56-477e-b533-1c29e5e04269
    amount:            { type: f64 }         # whole major units (UAH), rounded up
    allowAmountChange: { type: bool }        # always false
    webhookUrl:        { type: string, format: url }
  SearchRequestCreated:
    id:         { type: string }             # = searchRequestId in webhooks
    paymentUrl: { type: optional<string> }   # widget URL with a query string

callbacks:
  - name: searchRequestWebhook
    method: POST
    path: /public/p2pay/deposit_webhook      # our route
    body: json::P2PayWebhookEnvelope
    response: { 200: none }

  P2PayWebhookEnvelope:
    data:      { type: string }              # JSON text of P2PayWebhookData, signed as-is
    signature: { type: string, format: base64 }  # DER ECDSA over SHA-256(data)
  P2PayWebhookData:
    searchRequestId: { type: string }
    status:          { type: P2PayStatus }
  signature:
    algorithm: ecdsa-sha256 (DER, base64)
    key: payments.p2_pay.public_key (PEM SPKI, EC P-192 in the default config)
    input: the raw `data` string bytes
```
