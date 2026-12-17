#include "billing/withdrawals/DeclineWithdrawal.hpp"

#include "service/BillingService.hpp"

boxpp::ServiceResult<TerminalDecision> BillingService::declineWithdrawal(const WithdrawalDecision& decision) noexcept
{
  return answered(billing::withdrawals::declineWithdrawal(*this, decision), as400Or503);
}
