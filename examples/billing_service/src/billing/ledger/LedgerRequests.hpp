#pragma once

#include "generated/cpp/boxpp/ServiceError.hpp"
#include "generated/cpp/enums/UpdateBalanceReason.hpp"
#include "generated/cpp/models/storage/PaymentTransactionData.hpp"
#include "storage/BillingTx.hpp"

#include <cstdint>
#include <functional>
#include <optional>

namespace billing::ledger
{

/// A ledger operation billing owes for a status row: written, in the transaction `tx` that records the
/// row, as an at-least-once call to the ledger's admin server (tx.getLedgerAtLeastOnce(payment),
/// docs/proposals/OUTBOX.md), delivered once that transaction commits. Its failure is the write's.
/// Empty: the row moves no money.
using LedgerPosting = std::function<std::optional<boxpp::ServiceError>(BillingTx& tx)>;

// The ledger operation each balance effect of today's code is (examples/ledger_service/COMPATIBILITY.md),
// as an at-least-once call built from the status row that causes it (a LedgerPosting, written with the
// row: payments::record). The row's uuid is the ledger's transaction_id (with the operation, its
// idempotency key) and the call's ordering key, so one payment's postings reach the ledger in order; the
// row's id is its state_row_id. An amount of 0 moves nothing: an empty LedgerPosting.
//
// TODO(billing): today's code moves no money on a deposit's PRM hold, release, refund or charge-back (a
// PRM hold is a row only, a refund is the provider's); the ledger's operations are there for when billing
// books them (COMPATIBILITY.md #80-82). Nothing here writes them.

/// DepositWebhookApprovedByPaymentProvider (reason 5, DepositApproveByPp): `cents` in the row's money
/// config, from the provider's clearing account to the player.
LedgerPosting depositApproved(const PaymentTransactionData& row, std::int64_t cents) noexcept;

/// WithdrawalRequestedByPlayer (reason 41): amount + fee + tax, available → pending.
LedgerPosting withdrawalRequested(const PaymentTransactionData& row, std::int64_t totalCents) noexcept;

/// WithdrawalWebhookApprovedByPaymentProvider (reason 44, WithdrawalApproveByPp): pending → the
/// provider; `getFeeCents` and `taxCents` are the parts of the total the house keeps and withholds.
LedgerPosting withdrawalPaid(const PaymentTransactionData& row, std::int64_t totalCents, std::int64_t feeCents, std::int64_t taxCents) noexcept;

/// A withdrawal back to available (cancels, provider declines, failed conversions): pending → available,
/// under `reason`.
LedgerPosting withdrawalReturned(const PaymentTransactionData& row, std::int64_t totalCents, billing_api::UpdateBalanceReason reason) noexcept;

/// PRM declines, the Risk Manager rejects (reasons 8, 91): pending → withheld. Today the money leaves
/// the player's rows (a confiscation); the ledger keeps it the player's, unplayable (COMPATIBILITY.md).
LedgerPosting getWithdrawalWithheld(const PaymentTransactionData& row, std::int64_t cents, billing_api::UpdateBalanceReason reason) noexcept;

} // namespace billing::ledger
