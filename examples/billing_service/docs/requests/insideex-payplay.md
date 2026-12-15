# Requests from the InsideEx / Payplay port

Shared changes InsideEx (15) and Payplay (16) need (src/billing/providers/insideex/, src/billing/providers/payplay/,
src/HttpCallbacksPost{Insideex,Payplay}{Deposit,Withdrawal}Webhook.cpp). Nothing here is needed to compile; 1 and
2 are contracts the core flows must keep, 3 is needed for any payment to work at run time, 4-6 are clean-ups.

## 1. The deposit core: two kinds of Internal failure from `requestDeposit` (contract, please confirm)

- **What**: the core deposit flow (`requestDeposit` dispatch, today's DepositAPI.cpp:394-575) must tell apart:
  - `internal(DepositErrorCode::DepositPreparationFailed, text)`: today's provider **threw**. The provider wrote
    nothing of its own for this step; the core writes `DepositLinkGenerationByPaymentProviderFailed` (reason
    `DepositLinkGenerationByPpFail`, request = the player's request, response = `text`) and answers 500
    `DepositPreparationFailed`. InsideEx/Payplay return it for: a missing first/last name (InsideEx), the
    provider-currency check, a missing `pay_url` / `order` / `acquiring_url`, and after writing their own
    `DepositCurrencyConversionFailed` row (today that throw also ends in the core's row: two failure rows).
  - `internal(text)` **without a code**: today's provider *returned* its `{"error":{"code":4,…}}` after writing
    its own `DepositLinkGenerationByPaymentProviderFailed` row (`depositCreationFail`: the provider's call
    failed). The core passes it on untouched (today: a generic 500 with the code dropped, DA:297-300) and
    writes **no** row.
- **Why**: PORTING_GUIDE's "Contracts" names both cases internal(…), which collide when the code is
  DepositPreparationFailed. With the split above the rows are today's: one for a failed call, two for a failed
  conversion.

## 2. The withdrawal core: notification and rollback (contract, please confirm)

- **What**: `finalizeWithdrawalApproval`'s part for InsideEx and Payplay (WithdrawalAPI.cpp:1380-1464) stays in the
  core: on success it commits and emits `events::balanceUpdated` with reason `WithdrawalRequestApproveByPp` and
  the request's card holder, phone and crypto wallet; on any BillingFailure (`providerFailed` for a failed payout, the
  `internal(…)`s for a refused currency or a failed conversion) it rolls the approval back and answers the
  failure. The providers write only `WithdrawalRequestApprovedByPaymentProvider` and emit nothing.
- **Why**: today the notification is the caller's, not the provider's. A failed payout used to be committed as
  a success (the JSON-array bug, both providers): here it is `providerFailed`, rolled back ("review — changed
  from today" at both call sites).

## 3. Hints rows for InsideEx and Payplay (needed at run time)

- **What**: `db/billing/migrations/20261215000002_providers.sql` seeds `payment_provider` rows 15 and 16 but no
  `hints_per_currency_per_payment_provider` rows for them. Both providers refuse every payment (as today) unless
  a hints row has their processing currency: ARS (32) for InsideEx, USD (840) for Payplay deposits and USDT
  (2004) for Payplay payouts. Today's rows (amounts in cents):

  | provider, currency | deposit min / max / default, hints | withdrawal steps, max, default, hints | Source |
  | --- | --- | --- | --- |
  | 15 (InsideEx), 840 USD | 200 / 860000 / 200, `[200,500,1000,2500,5000,10000,20000,25000,30000,40000,50000,60000,70000,80000,90000,100000]` | `[500]`, 860000, 1500, `[500,1500,3000,5000,10000,20000]` | V1.287:6-21 |
  | 15 (InsideEx), 32 ARS | 1 / 500000 / 1, `[]` | `[1]`, 5000000, 1, `[]` | V1.287:6-21 |
  | 16 (Payplay), 2004 USDT | 500 / 999999999 / 500, `[]` | `[1000]`, 999999999, 1000, `[]` | V1.297:7-23 |
  | 16 (Payplay), 840 USD | 600 / 999999999 / 500 (below min, bug 18), `[600,1000,2500,5000,10000,20000]` | `[2000]`, 999999999, 2000, `[2000,3000,5000,7500,10000,20000]` | V1.297:7-23 |

- **Why**: today's `getPaymentProviderCurrencies` check (ExchangeCalculator.cpp:201-213) reads these rows. Also
  note the seed has Payplay's `withdrawal_fee_ratio` NULL where today's is 0 (same fee: 0).

## 4. Shared helpers now copied per provider (clean-up)

- `errorJson(code, description)` — today's `{"error":{"code","description"}}` text — is in
  `insideex/InsideExErrorJson` and `payplay/PayplayErrorJson`; one copy in `billing/core/` would serve every
  provider that keeps today's exception texts.
- `maskedPocketAddress` (`insideex/InsideExCardMask`) is Internal's `maskedCard`
  (`internal/InternalPayoutRequest`): one `billing/payments/CardMask` (first 6 + `+` + last 4).
- `linkFeeOf` (the link row's fee, today's scalar subquery `a`), `approvalOf` (today's
  `getLatestWithdrawalApprovalAmounts`), `callbackRow`, `deltaOf` and `notifyPlayer` are the same in
  `InsideExWebhooks.cpp` and `PayplayWebhooks.cpp` (and, by the notes, in FourBill's and Payplace's): a
  `storage::latestApprovalRow(tx, uuid)` and a `storage::linkFee(tx, uuid)` in `PaymentRows`, and an
  `events::balanceUpdatedFor(tx, settings, row, reason, withDelta)` in `Events`, would remove the copies.

## 5. Example settings (for whoever owns config/)

`config/billing.example.json` needs `providers.insideex` (InsideExSettings: `api_key`, `base_url`,
`deposit_description`, `deposit_webhook_url`, `withdrawal_webhook_url`, `result_url`) and `providers.payplay`
(PayplaySettings: `api_key`, `base_url`, `slug`, `result_url`, `deposit_webhook_api_key`,
`withdrawal_webhook_api_key`) blocks with placeholder values. Today's `deposit_url` / `withdrawal_url` are the
paths of `protocol/spec/clients/InsideExApi.yaml` and `PayplayApi.yaml`; Payplay's three unused settings are
dropped.

## 6. boxpp (for the owner)

- `TODO(boxpp)`: a model field can't be named `fields`, but InsideEx's pay link body has `data.fields`: the
  request is built as `InsideExDepositRequest { data: json }`, the `fields` object added by hand
  (InsideExIntegration.cpp). A wire-name key (`wire: fields`) would make it a plain model.
- `TODO(boxpp)`: a `ClientResult` keeps no body for an undeclared status; today both providers store the
  provider's error answer on the failure row.
