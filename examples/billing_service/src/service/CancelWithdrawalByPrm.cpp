#include "billing/withdrawals/CancelByPrm.hpp"
#include "service/BillingService.hpp"

boxpp::ServiceResult<void> BillingService::cancelWithdrawalByPrm(const WithdrawalDecision& decision) noexcept
{
  return answered(billing::withdrawals::cancelWithdrawalByPrm(*this, decision), as400Or503);
}
