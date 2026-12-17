#include "billing/withdrawals/ApproveWithdrawalLegacy.hpp"

#include "service/BillingService.hpp"

boxpp::ServiceResult<PspAnswer> BillingService::approveWithdrawalLegacy(const WithdrawalApprove& approval) noexcept
{
  return answered(billing::withdrawals::approveWithdrawalLegacy(*this, approval), as400Or502Or503);
}
