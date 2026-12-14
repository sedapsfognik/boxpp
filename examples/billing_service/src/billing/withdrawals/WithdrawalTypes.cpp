#include "billing/withdrawals/WithdrawalTypes.hpp"

namespace billing::withdrawals
{

bool isWithdrawalType(billing_api::TransactionType type) noexcept
{
  switch (type)
  {
    case billing_api::TransactionType::WithdrawalRequestedByPlayer:
    case billing_api::TransactionType::WithdrawalRequestedByPlayerFailed:
    case billing_api::TransactionType::WithdrawalApprovedByPrm:
    case billing_api::TransactionType::WithdrawalDeclinedByPrm:
    case billing_api::TransactionType::WithdrawalCancelledByPlayer:
    case billing_api::TransactionType::WithdrawalRequestApprovedByPaymentProvider:
    case billing_api::TransactionType::WithdrawalRequestDeclinedByPaymentProvider:
    case billing_api::TransactionType::WithdrawalWebhookApprovedByPaymentProvider:
    case billing_api::TransactionType::WithdrawalWebhookDeclinedByPaymentProvider:
    case billing_api::TransactionType::WithdrawalConversionToPaymentProviderCurrencyFailed:
    case billing_api::TransactionType::WithdrawalConversionFromPaymentProviderCurrencyFailed:
    case billing_api::TransactionType::WithdrawalWebhookQueuedByPaymentProvider:
    case billing_api::TransactionType::WithdrawalRequestApprovalPeriodExpired:
    case billing_api::TransactionType::WithdrawalCancelledByPrm:
    case billing_api::TransactionType::WithdrawalWebhookExpiredByPaymentProvider:
    case billing_api::TransactionType::WithdrawalApprovedByRiskManager:
    case billing_api::TransactionType::WithdrawalRejectedByRiskManager:
    case billing_api::TransactionType::WithdrawalCancelledByRiskManager:
      return true;
    default:
      return false;
  }
}

} // namespace billing::withdrawals
