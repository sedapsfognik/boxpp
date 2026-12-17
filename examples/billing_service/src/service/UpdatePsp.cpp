#include "billing/catalog/PspAdmin.hpp"
#include "service/BillingService.hpp"

boxpp::ServiceResult<PspRef> BillingService::updatePsp(const PspUpdate& update) noexcept
{
  return answered(billing::catalog::updatePsp(*this, update), as400Or503);
}
