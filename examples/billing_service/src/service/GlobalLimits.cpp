#include "logic/catalog/GlobalLimitList.hpp"
#include "service/BillingService.hpp"

boxpp::ServiceResult<GlobalLimits> BillingService::getGlobalLimits() noexcept
{
  return boxpp::ServiceResult<GlobalLimits>::of(billing::catalog::getGlobalLimits(getSettings()));
}
