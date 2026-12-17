#pragma once

#include "generated/cpp/boxpp/ServiceError.hpp"
#include "generated/cpp/enums/TransactionType.hpp"
#include "generated/cpp/models/storage/PaymentTransactionData.hpp"

#include <optional>
#include <string>

#include <boxpp/service/ServiceResult.hpp>

namespace billing::withdrawals
{

// The payment state machine's gate (today's AccountAPI::isTransitionAllowed, WithdrawalAPI.cpp:2859-2950,
// and isPrmFinalApprovalAllowedFromPrevious, WithdrawalAPI.cpp:300-330): may a payment whose latest row
// has type `previous` (std::nullopt when it has none, today's Invalid) take a row of `newType`. The deposit types are here too:
// today's function is one for both.

/// A PRM outcome (approve, decline, cancel; the Risk Manager's terminal decisions write the same types)
/// after `previous`: after the player's request; never after the legacy WithdrawalApprovedByRiskManager;
/// after a failed conversion; after a legacy Risk Manager reject or cancel unless the latest row's
/// response marks it terminal (`latestResponse`, TerminalResponse).
bool isPrmFinalApprovalAllowedFromPrevious(billing_api::TransactionType previous, const std::optional<std::string>& latestResponse) noexcept;

/// Whether `newType` may follow `previous`; a BadRequest IncorrectNewTransactionTypeId for a type the
/// gate has no rule for (today's throw).
boxpp::ServiceResult<bool> isTransitionAllowed(billing_api::TransactionType newType,
                                               const std::optional<billing_api::TransactionType>& previous,
                                               const std::optional<std::string>& latestResponse) noexcept;

/// The gate on a payment's latest row (std::nullopt: no row), as every flow answers it: nothing when
/// allowed, else 400 IncorrectPreviousTransactionTypeId "inappropriate previous transaction type state
/// id: N" (N is 0 without a row, as today; or the unknown-type failure above).
std::optional<boxpp::ServiceError> checkTransition(billing_api::TransactionType newType, const std::optional<PaymentTransactionData>& latest) noexcept;

} // namespace billing::withdrawals
