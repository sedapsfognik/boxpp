# Requests from the deposit core and the read/admin endpoints

Area: `src/billing/deposits/`, `cashier/`, `transactions/`, `accounts/`, `catalog/`, `storage/ProviderCatalog.cpp`,
`storage/PaymentMethods.cpp`, their handlers in `src/`, `tests/{CashierHints,DepositLimits,TransactionReport,AccountViews}Test.cpp`.
The code is written as if each request below were merged, unless it says otherwise.

## 1. Spec: the receipt endpoint repeats the uuid (BillingService.yaml + models/requests/ReceiptSet.yaml)

`http/admin/post/transactions/{transaction_uuid}/receipt` takes the uuid in the path (`TransactionPath`) and again
in the body (`ReceiptSet.transaction_uuid`), and declares no 400. Either drop `transaction_uuid` from `ReceiptSet`
(today's body is only `receipt_id`, GE:662) or declare `400: json::Error`. Until then
`src/HttpAdminPostTransactionsTransactionUuidReceipt.cpp` answers a body naming another payment with 404 (marked
TODO(billing)); with the field dropped, delete that check.

## 2. account_service: LimitCheckAnswer should name the crossed limit (clients/AccountServiceApi.yaml, models/account/LimitCheckAnswer.yaml)

Today's refusal text is `request failed due to deposit limit[<result> -> <crossed limit as Funds>], requested: N,
allowed: M` (DA:351-354). `LimitCheckAnswer` has only `result` and `allowed`, so for a player-limit or Ludoman refusal
the allowed amount stands in for the crossed limit (`billing/deposits/DepositLimits.hpp`, `accountLimit`). Add
`crossed_limit: optional<CentsOrZero>` to `LimitCheckAnswer`; then `accountLimit` takes it (one line).

## 3. Today's other error codes (enums + billing/core/Failures)

Four 400s carry today's codes from enums billing doesn't have; here they carry none (each marked TODO(billing)):

| Today | Where here |
| --- | --- |
| `RequestTransactionsErrorCode::InvalidTimerange`, `MaximumTransactionLimitFailed` | `billing/transactions/TransactionHistory.cpp` |
| `CurrencyErrorCode::InvalidCurrencyType` (exchange rate; net deposit's `MoneyTypeErrorCode` is now the model's 400) | `billing/catalog/ExchangeRates.cpp` |
| `UpdatePaymentProviderErrorCode::InvalidPaymentProvider` | `billing/catalog/ProviderAdmin.cpp` |

If they should keep their codes: the enums in `protocol/spec/enums/` and a `badRequest(<Enum>, text)` overload each
in `billing/core/Failures.hpp`.

## 4. Storage: aggregates billing now does in memory (billing/storage/PaymentRows)

Three reads load a player's rows and aggregate them in C++ where today's code runs one SQL query (each marked
TODO(billing)); fine for today's volumes, worth a query each later:

- the global deposit limits' usage (`GlobalLimitUsageData`: approved deposits since a time + pending deposits of all
  time, per player and money config; BS:252-285) — `billing/deposits/DepositLimitCheck.cpp` over `playerRows`;
- the transaction list's grouping and paging (first and latest row per uuid, GE:401-450) —
  `billing/transactions/TransactionHistory.cpp` over `allPlayerRows`;
- the net deposit (SUM/MIN/MAX, GE:1298-1310) — `billing/catalog/NetDeposits.cpp` over `playerRows`.

## 5. Contract with the Payplace port (approveDepositByPrm, deposits)

- **PRM approval** (`billing/deposits/DepositApprovals.cpp`): the core locks the payment, calls
  `integration->approveDepositByPrm(tx, uuid, comment)` and then, in the same transaction, writes the
  `BalanceUpdated` event (reason `DepositApproveByPp`, `delta` = the payment's latest row's funds, `bonuses_updated`
  true) and, unless the provider is PayplaceIban, the `FiscalReceiptRequested` event from the **`fiscal_request`
  object of `ProviderAnswer.answer`** (today's `result["fiscal_request"]`, DA:1978-1996). So the Payplace
  integration's `approveDepositByPrm` must not write those two events itself, and its answer JSON must carry
  `fiscal_request` for a card deposit (without it no receipt is requested and an error is logged). It writes the
  approved row with `payments::record` and its ledger effect; the core delivers the posting after the commit.
- **Deposits**: for PayplaceIban, PayplaceCard and PayplaceAppleGooglePay the core refuses a player without
  `profile.kyc` before dispatching (today's DA:450-479: the `DepositLinkGenerationByPaymentProviderFailed` row and 500
  `DepositPreparationFailed`, bug B8 kept), so the integration may rely on `context.profile.kyc()` being present.
- `billing/transactions/TransactionViews.cpp` reads a stored Payplace answer's failure reason with
  `providers::payplace::failureReasonOf` (PayplaceCodes.hpp) and `PayplaceFailureReason`'s number.
- `billing/accounts/PaymentAccountList.cpp` masks IBANs with `providers::payplace::maskedIban`. The same function
  also exists as `billing::withdrawals::maskIban` (withdrawals/RequisiteMasks.hpp): one of them should go.

## 6. Spec: one new model

`protocol/spec/models/core/DepositLimitVerdict.yaml` (result, crossed_limit, allowed): one limit check's verdict
(today's `LimitsCheckResult` for a deposit), used by `billing/deposits/DepositLimits`. `check-spec.sh` passes with it.
