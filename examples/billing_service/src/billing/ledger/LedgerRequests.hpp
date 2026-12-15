#pragma once

#include "generated/cpp/enums/UpdateBalanceReason.hpp"
#include "generated/cpp/models/storage/NewLedgerPostingData.hpp"
#include "generated/cpp/models/storage/PaymentTransactionData.hpp"

#include <cstdint>
#include <optional>

namespace billing::ledger
{

// The ledger operation each balance effect of today's code is (examples/ledger_service/COMPATIBILITY.md),
// as an outbox posting built from the status row that causes it. The row's uuid is the ledger's
// transaction_id (with the operation, its idempotency key), the row's id its state_row_id. An amount
// of 0 moves nothing: std::nullopt, no posting.

/// DepositWebhookApprovedByPaymentProvider (reason 5, DepositApproveByPp): `cents` in the row's money
/// config, from the provider's clearing account to the player.
std::optional<NewLedgerPostingData> depositApproved(const PaymentTransactionData& row, std::int64_t cents) noexcept;

/// WithdrawalRequestedByPlayer (reason 41): amount + fee + tax, available → pending.
std::optional<NewLedgerPostingData> withdrawalRequested(const PaymentTransactionData& row, std::int64_t totalCents) noexcept;

/// WithdrawalWebhookApprovedByPaymentProvider (reason 44, WithdrawalApproveByPp): pending → the
/// provider; `feeCents` and `taxCents` are the parts of the total the house keeps and withholds.
std::optional<NewLedgerPostingData>
withdrawalPaid(const PaymentTransactionData& row, std::int64_t totalCents, std::int64_t feeCents, std::int64_t taxCents) noexcept;

/// A withdrawal back to available (cancels, provider declines, failed conversions): pending → available,
/// under `reason`.
std::optional<NewLedgerPostingData>
withdrawalReturned(const PaymentTransactionData& row, std::int64_t totalCents, billing_api::UpdateBalanceReason reason) noexcept;

/// PRM declines, the Risk Manager rejects (reasons 8, 91): pending → withheld. Today the money leaves
/// the player's rows (a confiscation); the ledger keeps it the player's, unplayable (COMPATIBILITY.md).
std::optional<NewLedgerPostingData> withdrawalWithheld(const PaymentTransactionData& row, std::int64_t cents, billing_api::UpdateBalanceReason reason) noexcept;

} // namespace billing::ledger
