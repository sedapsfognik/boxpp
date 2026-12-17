#include "billing/deposits/DepositRequests.hpp"
#include "service/BillingService.hpp"

boxpp::ServiceResult<DepositStarted> BillingService::requestDepositByStaff(const billing_api::PlayerId& player, const DepositRequest& request) noexcept
{
  return answered(billing::deposits::requestDeposit(*this, player, request, true), as400Or503);
}
