#include "billing/withdrawals/ApproveWithdrawal.hpp"

#include "service/BillingService.hpp"

// The approval pays out through the provider: a failed payout answers 502.

boxpp::ServiceResult<PspAnswer> BillingService::approveWithdrawal(const WithdrawalApprove& approval) noexcept
{
  return answered(billing::withdrawals::approveWithdrawal(*this, approval), as400Or502Or503);
}
