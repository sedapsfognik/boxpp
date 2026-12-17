#include "billing/catalog/NetDeposits.hpp"
#include "service/BillingService.hpp"

boxpp::ServiceResult<NetDeposit> BillingService::netDeposit(const NetDepositQuery& query) noexcept
{
  return answered(billing::catalog::netDeposit(*this, query), as503);
}
