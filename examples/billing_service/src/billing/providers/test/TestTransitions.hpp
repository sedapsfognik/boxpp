#pragma once

#include "generated/cpp/enums/TransactionType.hpp"

#include <optional>
#include <string>

namespace billing::providers::test
{

// Today's isTransitionAllowed (WithdrawalAPI.cpp:2859-2950), for the statuses the Test provider's
// callbacks write. TODO(billing): the withdrawal flows port the whole check; this is the part the Test
// callbacks use, kept beside them until one shared copy exists.

/// Whether `next` may follow `previous`, the payment's latest row (std::nullopt when it has none):
/// a deposit callback's Approved, Declined or Queued after LinkGenerated or Queued; a withdrawal callback's
/// Approved, Declined, Queued (or the approval period's expiry) after RequestApprovedByPaymentProvider or
/// Queued. Any other `next` is refused (today it is a 400 IncorrectNewTransactionTypeId; no Test path asks).
bool transitionAllowed(billing_api::TransactionType next, std::optional<billing_api::TransactionType> previous) noexcept;

/// Today's refusal text: "inappropriate previous transaction type state id: <number>", 0 for no row.
std::string refusedTransitionText(std::optional<billing_api::TransactionType> previous) noexcept;

} // namespace billing::providers::test
