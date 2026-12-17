#include "billing/withdrawals/RequestWithdrawal.hpp"

#include "service/BillingService.hpp"

boxpp::ServiceResult<WithdrawalStarted> BillingService::requestWithdrawal(const billing_api::PlayerId& player, const WithdrawalRequest& request) noexcept
{
  return answered(billing::withdrawals::requestWithdrawal(*this, player, request), as400Or503);
}
