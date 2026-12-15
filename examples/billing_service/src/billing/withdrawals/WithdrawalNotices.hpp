#pragma once

#include "billing/storage/BillingTx.hpp"
#include "generated/cpp/models/FundsOrZero.hpp"
#include "generated/cpp/models/core/BillingFailure.hpp"
#include "generated/cpp/models/events/BalanceUpdated.hpp"
#include "generated/cpp/models/settings/BillingSettings.hpp"
#include "generated/cpp/models/storage/PaymentTransactionData.hpp"

#include <optional>

namespace billing::withdrawals
{

// Today's notifyBalanceUpdated after a withdrawal step (BalanceController.cpp:3478-3534), as billing's
// BalanceUpdated event, written in the step's own transaction.

/// Writes the event `fields` make; Internal when they break the model (a bug).
std::optional<BillingFailure> notifyBalanceUpdated(BillingTx& tx, const BillingSettings& settings, const BalanceUpdated::Fields& fields) noexcept;

/// A row's money config and amount as a notice's `delta`.
std::optional<FundsOrZero> deltaOf(const PaymentTransactionData& row) noexcept;

} // namespace billing::withdrawals
