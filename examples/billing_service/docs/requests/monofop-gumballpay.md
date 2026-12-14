# Requests from the MonoFop (CastaPay) and GumBallPay port

Shared changes the two providers need (src/billing/providers/monofop/, src/billing/providers/gumballpay/,
src/HttpCallbacksPostCastaPayDepositWebhook.cpp). The code is written as if 1 were merged.

## 1. `BillingPlayerProfile` carries GumBallPay's personal data (needed: the code uses it)

- **What**: add to `protocol/spec/models/account/BillingPlayerProfile.yaml`:
  ```yaml
  first_name: optional<string> # player.first_name
  second_name: optional<string> # player.second_name (GumBallPay's last_name)
  date_of_birth: optional<DateText> # player.dob, YYYY-MM-DD
  address1: optional<string> # player.address1
  city: optional<string> # player.city
  zip: optional<string> # player.zip
  phone: optional<string> # the player's latest active phone (phone_per_player_link, archived_at IS NULL)
  registration_country_code: optional<string> # ISO alpha-2 of the country of the player's registration IP track (PlayerData::getCountryCodeByEmail)
  ```
  and the matching fields in account_service's `GET /private/billing/players/{player_id}/profile`
  (`TODO(account_service)`, as the rest of the profile).
- **Why**: today `GumBallPayPp::requestDeposit` reads them from account_service's tables (`player` left-joined with
  the active email and phone, `GumBallPayPp.cpp:134-162`; the country from `ip_track`/`country`,
  `PlayerData.cpp:960-980`) and sends them in the sale form. `GumBallPayIntegration.cpp` (`saleForm`) reads
  `profile.first_name()`, `second_name()`, `date_of_birth()`, `address1()`, `city()`, `zip()`, `phone()`,
  `registration_country_code()`; it doesn't compile without them. The e-mail is the profile's existing `email`.
  Names are free to change; tell me (or edit `saleForm`) if they do.

## 2. Example settings (for the config's owner)

`config/billing.example.json` has `"providers": {}`. The two blocks, with placeholder values (never real ones):

```json
"mono_fop": {
  "deposit_api_address": "https://castagpt.com/api/MonobankProcessor.php?is_test=1",
  "merchant_api_base_url": "https://api.monobank.ua/api/merchant",
  "secret_key": "<Monobank merchant token>",
  "deposit_webhook_url": "https://<callbacks host>/casta_pay/deposit_webhook",
  "result_url": "https://<website>/depositresult?order_id=",
  "timeout_ms": 30000
},
"gumballpay": {
  "base_url": "https://sandbox.gumballpay.com/paynet/api/v2",
  "group_id": "<endpoint group id>",
  "login": "<merchant login>",
  "control_key": "<merchant control key>",
  "currency": "EUR",
  "success_url": "https://<website>/depositsuccess",
  "fail_url": "https://<website>/depositfail",
  "whitelist_emails": [],
  "time_allowed_to_use_deposit_link_ms": 600000,
  "check_deposit_frequency_ms": 30000,
  "timeout_ms": 30000
}
```

Today's `defaults.py:49-51` commits a GumBallPay control key and login (bug #21): don't copy them; rotate them.

## 3. For whoever ports `POST /public/validate_card` (GumBallPay's card whitelisting)

Not in this port. `GumBallPaySettings.whitelist_emails` is there for it, and
`billing::providers::gumballpay::cardMaskOf` (`GumBallPayCards.hpp`) gives the mask the same way (16 digits only).

## 4. The GumBallPay poller, if it is ever turned on (for the owner)

`billing::providers::gumballpay::checkPendingDeposits(Billing&)` (`GumBallPayPoller.hpp`) is one round of today's
never-started poller. Turning it on is a decision, not a port: a `chron/gumballpay_deposits` job every
`check_deposit_frequency_ms` in `BillingService.yaml` and a handler that calls it. Not requested now (today's
deposits are never completed: kept).
