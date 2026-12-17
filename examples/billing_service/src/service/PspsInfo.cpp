#include "billing/catalog/PspAdmin.hpp"
#include "service/BillingService.hpp"

boxpp::ServiceResult<PspsInfo> BillingService::pspsInfo() noexcept
{
  return answered(billing::catalog::pspsInfo(*this), as503);
}
