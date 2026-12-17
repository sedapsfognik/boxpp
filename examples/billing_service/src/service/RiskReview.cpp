#include "billing/withdrawals/RiskReview.hpp"

#include "service/BillingService.hpp"

boxpp::ServiceResult<PspAnswer> BillingService::riskReview(const WithdrawalRiskReview& review) noexcept
{
  return answered(billing::withdrawals::reviewWithdrawal(*this, review), as400Or502Or503);
}
