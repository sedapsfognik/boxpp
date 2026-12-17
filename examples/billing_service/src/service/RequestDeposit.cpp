#include "billing/deposits/DepositRequests.hpp"
#include "service/BillingService.hpp"

boxpp::ServiceResult<DepositStarted> BillingService::requestDeposit(const billing_api::PlayerId& player, const DepositRequest& request) noexcept
{
  return answered(billing::deposits::requestDeposit(*this, player, request, false), as400Or503);
}
