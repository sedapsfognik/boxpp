#include "billing/catalog/PspAdmin.hpp"
#include "service/BillingService.hpp"

boxpp::ServiceResult<PspRef> BillingService::addPsp(const PspCreate& psp) noexcept
{
  return answered(billing::catalog::addPsp(*this, psp), as400Or503);
}
