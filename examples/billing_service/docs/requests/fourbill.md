# Requests from the 4bill port (FourBillPix 13, FourBillMercadoPago 17)

Shared changes 4bill needs (src/billing/providers/fourbill/, src/HttpCallbacksGetFourbill*.cpp,
protocol/spec/clients/FourBillApi.yaml, protocol/spec/{models,enums}/providers/fourbill/). The code is written
as if 1 were merged; 2-4 are contracts the core flows must keep; 5 is configuration.

## 1. Nested provider folders must be include directories of the generated code (needed to compile)

- **What**: `cmake/BoxppCodegen.cmake` (or billing's `cmake/BillingProtocol.cmake`) adds only the first level of
  `models/` as include directories (`_MODEL_SUBDIR_INCLUDES`: `models/providers/`, not
  `models/providers/fourbill/`) and only the root of `enums/`. The generators write a nested model or enum
  into the mirrored folder (`generated/cpp/models/providers/fourbill/FourBillAuth.hpp`,
  `generated/cpp/enums/providers/fourbill/FourBillTrafficType.hpp`), and a generated model includes what it
  nests **by file name** (`#include "FourBillTrafficType.hpp"`, `#include "FourBillAuth.hpp"`). So every
  folder under `models/` and `enums/` (recursively) must be an include directory, or the generated
  `FourBillDepositFields.hpp` and `FourBillCreateDepositRequest.hpp` don't compile. The same holds for every
  provider under `providers/<name>/`.
- **Why**: PORTING_GUIDE puts each provider's models and enums in `providers/<dir>/`. Hand-written code
  includes the mirrored path (`generated/cpp/models/providers/fourbill/…`, `generated/cpp/enums/providers/fourbill/…`),
  as the generated clients do.

## 2. For the deposit flow's owner: which failures mean "the provider wrote its row"

- `internal(DepositPreparationFailed, text)`: everything today's 4bill code **throws** (no X-Real-Ip when
  required, no document id / names / e-mail, no provider row, a 200 without `pay_url`, no settings). Nothing
  written: the core writes `DepositLinkGenerationByPaymentProviderFailed` (response = text) and answers 500.
  One case writes its own `DepositCurrencyConversionFailed` row first and still wants the core's row (the
  base-currency conversion: today it writes, then throws, so two rows).
- `internal(DepositCurrencyConversionFailed, text)`: the provider wrote `DepositCurrencyConversionFailed`.
- `internal(text)` **without a code**: 4bill refused the deposit; the provider wrote
  `DepositLinkGenerationByPaymentProviderFailed` itself (today's method returns its error, it doesn't throw,
  and the 500 drops the code). The core must pass it on without writing a row.
- The `BalanceUpdated(DepositLinkGenerationByPp)` after a link (DepositAPI.cpp:220-230) is the core's.

## 3. For the withdrawal flow's owner

- `requestWithdrawal` writes `WithdrawalRequestApprovedByPaymentProvider` **and** the player's
  `BalanceUpdated(WithdrawalRequestApproveByPp)` (with card holder, phone, wallet) in the approval's `tx`
  (today the dispatch notifies after its commit, WithdrawalAPI.cpp:1318-1328 and 1361-1371). The core must
  not send a second one for providers 13 and 17.
- It reads `context.customer_ip()` as today's `requestToPp["X-Real-Ip"]` (the player's IP when they asked,
  not the approver's), `context.profile().email()` as today's `getWithdrawalParametersV2` e-mail, and the
  amount from `context.original_row()`; it appends after `context.approval_row()`.
- A refused payout is `providerFailed(text)` (502) and rolls the approval back, for both methods (Mercado
  Pago's is a "review — changed from today", see FourBillPayouts.cpp).
- The webhook's approval amounts are the latest `WithdrawalApprovedByPrm` **or**
  `WithdrawalApprovedByRiskManager` row (today's `getLatestWithdrawalApprovalAmounts`): the approval rows need
  their `amount` and `fee` set as today (type 11: `fee = latest.fee`).

## 4. For whoever owns `payments::` (clean-up, no change needed now)

4bill's conversion-failure rows are the same lambda as every other provider's (`depositCurrencyConversionFail`);
the Kvitum/P2Pay request's `payments::recordConversionFailure` would replace
`FourBillDeposits.cpp`'s `recordConversionFailure` and the webhooks' `conversionFailed`.

## 5. Settings (for the config's owner)

`providers.fourbill` (FourBillSettings) changes shape from today's three full URLs to one base URL (the
generated client adds `/transaction/create`, `/transaction/pay`, `/transaction/find`). Placeholder values,
never real ones:

```json
"fourbill": {
  "base_url": "https://api.betterbro.com",
  "timeout_ms": 30000,
  "deposit_webhook_url": "https://<callbacks host>/fourbill/deposit_webhook/%1%",
  "withdrawal_webhook_url": "https://<callbacks host>/fourbill/withdrawal_webhook/%1%",
  "result_url": "https://<website>/depositresult?order_id=",
  "account_id": 0,
  "available_languages": ["en", "pt"],
  "pix": {"secret_key": "<secret>", "payin_service_id": 0, "payout_service_id": 0, "point_id": 0, "wallet_id": 0},
  "mercado_pago": {"secret_key": "<secret>", "payin_service_id": 0, "payout_service_id": 0, "point_id": 0, "wallet_id": 0}
}
```

The two `secret_key`s come from the environment in production. The callback URLs move from today's
`$API_PUBLIC_HOST/public/fourbill/…` to the `callbacks` server: 4bill keeps calling the URL each transaction
was created with, so the old routes must forward (or keep answering) until the last old transaction is final.

## 6. Hints and provider rows

Provider rows 13 (`FourBill`, BRL, 0.03 / 0.03) and 17 (`FourBillARS`, ARS, 0.07 / 0.035) and their hints
(13: USD and BRL; 17: ARS and USD; values in docs/source-notes/fourbill.md §1) must be in the seed migration:
`requestDeposit` and `requestWithdrawal` read the provider's currency and fees from `payment_provider`.
