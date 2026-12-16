#pragma once

#include "generated/cpp/models/PspAnswer.hpp"
#include "generated/cpp/models/requests/WithdrawalRiskReview.hpp"

#include <boxpp/service/ServiceResult.hpp>

class BillingService;

namespace billing::withdrawals
{

/// The Risk Manager's terminal decision from the support bot (today's reviewWithdrawalByRiskManager,
/// WithdrawalAPI.cpp:827-1036), the same lane as PRM's: APPROVED approves and pays out (the provider's
/// answer), REJECTED declines (the money withheld), CANCELLED cancels (the money returned); both of the
/// latter answer {"terminal": true}. The outcome row keeps the review envelope (ReviewComments).
boxpp::ServiceResult<PspAnswer> reviewWithdrawal(const BillingService& billing, const WithdrawalRiskReview& request) noexcept;

} // namespace billing::withdrawals
