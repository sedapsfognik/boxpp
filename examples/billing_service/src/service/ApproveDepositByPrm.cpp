#include "billing/deposits/DepositApprovals.hpp"
#include "service/BillingService.hpp"

boxpp::ServiceResult<void> BillingService::approveDepositByPrm(const DepositApproveByPrm& approval) noexcept
{
  return answered(billing::deposits::approveDepositByPrm(*this, approval), as400Or503);
}
