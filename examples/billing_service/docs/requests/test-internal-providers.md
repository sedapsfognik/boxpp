# Requests from the Test / Internal / InternalCrypto port

Shared changes the providers that call no one need (src/billing/providers/test/, src/billing/providers/house/,
the three admin handlers). The code is written as if 1 were merged; 2 and 3 are for the owners of the flows.

## 1. `WithdrawalContext` carries the Test provider's two flags (needed: the code uses them)

- **What**: add to `protocol/spec/models/core/WithdrawalContext.yaml`:
  ```yaml
  fail_funds_conversion: optional<bool> # Test provider: from the approval's request
  fail_withdrawal_preparation: optional<bool> # Test provider: from the approval's request
  ```
  and have the approval flow (finalizeWithdrawalApproval's port) copy them from `WithdrawalApprove`
  (which already has both) into the context it passes to the provider.
- **Why**: today `prepareTestsPaymentProviderWithdrawal` reads them from the approve request's body
  (TestsPaymentProviderAPI.cpp:155, 180; WithdrawalAPI.cpp:1643-1678). `TestIntegration::requestWithdrawal`
  reads `context.fail_funds_conversion()` / `context.fail_withdrawal_preparation()`; it doesn't compile without them.

## 2. Which method the approval flow calls (for the withdrawal flow's owner)

Today's `finalizeWithdrawalApproval` (WithdrawalAPI.cpp:1236-1686) calls:

| Provider | Method here |
| --- | --- |
| Internal (7), InternalCrypto (12) | `approveWithdrawalByPrm(tx, context)` (records the provider-approved and paid rows at once) |
| Test (6) | `requestWithdrawal(tx, context)` (today's prepareTestsPaymentProviderWithdrawal, commitImmediately = false) |

Neither Internal class overrides `requestWithdrawal` (today's returns `{}` and is never called), and Test doesn't
override `approveWithdrawalByPrm`. The notification after the commit is the flow's: Test → `WithdrawalApproveByPp`,
Internal/InternalCrypto → `WithdrawalApproveByPrm` (with the funds; InternalCrypto also holder/phone/wallet).

Test's `fail_deposit_preparation` answers `internal(DepositPreparationFailed, "failed due to fail_deposit_preparation flag")`
and writes nothing, so the deposit flow writes the `DepositLinkGenerationByPaymentProviderFailed` row as for a
throwing provider (today Test writes that row itself, without the request text). Its `fail_funds_conversion`
writes its own row and answers `internal(DepositCurrencyConversionFailed, …)`: pass it on as is.

## 3. `InternalDepositWebhook`'s wire shape (optional; review)

- **What**: today's body is `{"transaction_uuid": "<uuid>"}` (InternalPp.cpp:226). The spec's
  `models/requests/InternalDepositWebhook.yaml` has one field `body: json`, so the caller must send
  `{"body": {"transaction_uuid": "<uuid>"}}`. Proposed: `transaction_uuid: string` instead (a string, not `uuid`,
  so that a missing or malformed one still answers today's 400 "failed to find transaction by uuid: …").
- **Where it touches**: `InternalWebhooks::depositWebhook` reads `webhook.body()` (the inner JSON) for the uuid and
  stores it as the row's response; with the flat model it would read `webhook.transaction_uuid()` and store the
  model's JSON. A five-line change; the code is written against the spec as it is, marked `TODO(billing)` in
  `src/HttpAdminPostInternalDepositWebhook.cpp`.

## 4. Card masking (optional)

`billing/providers/house/InternalPayoutRequest` has `maskedCard()` (first 6 + `+` + last 4, CardMask's form) for
the Internal payout's stored request. If other providers need to mask a PAN where today's code stores or logs one,
it belongs in the foundation (e.g. `billing/money/` or a `billing/cards/CardMasking`); move it there and the
Internal code calls it from there.
