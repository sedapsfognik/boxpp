#pragma once

#include "billing/app/Billing.hpp"
#include "billing/core/Outcome.hpp"
#include "generated/cpp/models/ProviderAnswer.hpp"
#include "generated/cpp/models/requests/WithdrawalRiskReview.hpp"

namespace billing::withdrawals
{

/// The Risk Manager's terminal decision from the support bot (today's reviewWithdrawalByRiskManager,
/// WithdrawalAPI.cpp:827-1036), the same lane as PRM's: APPROVED approves and pays out (the provider's
/// answer), REJECTED declines (the money withheld), CANCELLED cancels (the money returned); both of the
/// latter answer {"terminal": true}. The outcome row keeps the review envelope (ReviewComments).
Outcome<ProviderAnswer> reviewWithdrawal(const Billing& billing, const WithdrawalRiskReview& request) noexcept;

} // namespace billing::withdrawals
