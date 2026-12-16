#include "billing/psps/test/TestWebhookStatuses.hpp"

namespace billing::psps::test
{

billing_api::TransactionType depositRowType(billing_api::TestDepositWebhookStatus status) noexcept
{
  switch (status)
  {
    case billing_api::TestDepositWebhookStatus::DepositWebhookApprove:
      return billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider;
    case billing_api::TestDepositWebhookStatus::DepositWebhookDecline:
      return billing_api::TransactionType::DepositWebhookDeclinedByPaymentProvider;
    case billing_api::TestDepositWebhookStatus::DepositWebhookQueue:
      return billing_api::TransactionType::DepositWebhookQueuedByPaymentProvider;
  }

  return billing_api::TransactionType::DepositWebhookQueuedByPaymentProvider;
}

billing_api::UpdateBalanceReason depositReason(billing_api::TestDepositWebhookStatus status) noexcept
{
  switch (status)
  {
    case billing_api::TestDepositWebhookStatus::DepositWebhookApprove:
      return billing_api::UpdateBalanceReason::DepositApproveByPp;
    case billing_api::TestDepositWebhookStatus::DepositWebhookDecline:
      return billing_api::UpdateBalanceReason::DepositDeclineByPp;
    case billing_api::TestDepositWebhookStatus::DepositWebhookQueue:
      return billing_api::UpdateBalanceReason::DepositQueueByPp;
  }

  return billing_api::UpdateBalanceReason::DepositQueueByPp;
}

billing_api::TransactionType withdrawalRowType(billing_api::TestWithdrawalWebhookStatus status) noexcept
{
  switch (status)
  {
    case billing_api::TestWithdrawalWebhookStatus::WithdrawalWebhookApprove:
      return billing_api::TransactionType::WithdrawalWebhookApprovedByPaymentProvider;
    case billing_api::TestWithdrawalWebhookStatus::WithdrawalWebhookDecline:
      return billing_api::TransactionType::WithdrawalWebhookDeclinedByPaymentProvider;
    case billing_api::TestWithdrawalWebhookStatus::WithdrawalWebhookQueue:
      return billing_api::TransactionType::WithdrawalWebhookQueuedByPaymentProvider;
  }

  return billing_api::TransactionType::WithdrawalWebhookQueuedByPaymentProvider;
}

billing_api::UpdateBalanceReason withdrawalReason(billing_api::TestWithdrawalWebhookStatus status) noexcept
{
  switch (status)
  {
    case billing_api::TestWithdrawalWebhookStatus::WithdrawalWebhookApprove:
      return billing_api::UpdateBalanceReason::WithdrawalApproveByPp;
    case billing_api::TestWithdrawalWebhookStatus::WithdrawalWebhookDecline:
      return billing_api::UpdateBalanceReason::WithdrawalWebhookDeclineByPp;
    case billing_api::TestWithdrawalWebhookStatus::WithdrawalWebhookQueue:
      return billing_api::UpdateBalanceReason::WithdrawalWebhookQueueByPp;
  }

  return billing_api::UpdateBalanceReason::WithdrawalWebhookQueueByPp;
}

} // namespace billing::psps::test
