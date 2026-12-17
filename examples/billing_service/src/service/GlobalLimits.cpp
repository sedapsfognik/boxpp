#include "billing/catalog/GlobalLimitList.hpp"
#include "service/BillingService.hpp"

boxpp::ServiceResult<GlobalLimits> BillingService::globalLimits() noexcept
{
  return boxpp::ServiceResult<GlobalLimits>::of(billing::catalog::globalLimits(settings()));
}
