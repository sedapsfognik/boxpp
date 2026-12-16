#pragma once

#include "generated/cpp/boxpp/ServiceError.hpp"
#include "generated/cpp/models/requests/WithdrawalDecision.hpp"

#include <optional>

class BillingService;

namespace billing::withdrawals
{

/// PRM cancels a withdrawal: the money returns (today's cancelWithdrawalByPrm, WithdrawalAPI.cpp:2399-2436):
/// the withdrawal's original request row, then cancelWithdrawal (WithdrawalCancelledByPrm,
/// WithdrawalCancelByPrm, the comment) and the ledger posting delivered.
std::optional<boxpp::ServiceError> cancelWithdrawalByPrm(const BillingService& billing, const WithdrawalDecision& request) noexcept;

} // namespace billing::withdrawals
