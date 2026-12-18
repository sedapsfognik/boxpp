#include "logic/transactions/TransactionTypeSets.hpp"

#include <algorithm>

namespace billing::transactions
{

std::vector<billing_api::TransactionType> getDepositTypes() noexcept
{
  return {
    billing_api::TransactionType::DepositRequestedByPlayer,
    billing_api::TransactionType::DepositRequestedByPlayerFailed,
    billing_api::TransactionType::DepositLinkGeneratedByPaymentProvider,
    billing_api::TransactionType::DepositLinkGenerationByPaymentProviderFailed,
    billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider,
    billing_api::TransactionType::DepositWebhookQueuedByPaymentProvider,
    billing_api::TransactionType::DepositWebhookDeclinedByPaymentProvider,
    billing_api::TransactionType::DepositCurrencyConversionFailed,
    billing_api::TransactionType::DepositLinkExpired,
    billing_api::TransactionType::DepositWebhookAwaitFiatSent,
    billing_api::TransactionType::DepositWebhookAwaitFiatReceived,
    billing_api::TransactionType::DepositWebhookDispute,
    billing_api::TransactionType::DepositRefundedByPrmPersonMismatch,
    billing_api::TransactionType::DepositRefundedByPrmNonVerifiedCard,
    billing_api::TransactionType::DepositRefundedByPrmNonVerifiedAccount,
    billing_api::TransactionType::DepositWebhookAuthPending,
    billing_api::TransactionType::DepositWebhookAuthorized,
    billing_api::TransactionType::DepositWebhookRefundPending,
    billing_api::TransactionType::DepositWebhookRefunded,
    billing_api::TransactionType::DepositWebhookRefundedPartially,
    billing_api::TransactionType::DepositWebhookRefundFailed,
  };
}

std::vector<billing_api::TransactionType> getPendingDepositTypes() noexcept
{
  // TODO(billing): Payplace's card pre-auth (DepositWebhookAuthPending, Authorized) is not pending here, so it
  // doesn't count against the global limits (today's rule, BS:19-31); kept.
  return {
    billing_api::TransactionType::DepositRequestedByPlayer,
    billing_api::TransactionType::DepositLinkGeneratedByPaymentProvider,
    billing_api::TransactionType::DepositWebhookQueuedByPaymentProvider,
    billing_api::TransactionType::DepositWebhookAwaitFiatSent,
    billing_api::TransactionType::DepositWebhookAwaitFiatReceived,
    billing_api::TransactionType::DepositWebhookDispute,
  };
}

std::vector<billing_api::TransactionType> getReportableTypes() noexcept
{
  // TODO(billing): today's list leaves out DepositWebhookAwaitFiatSent, AwaitFiatReceived and Dispute, so a
  // player's list never shows a deposit in those statuses (TT:93-155); kept.
  return {
    billing_api::TransactionType::DepositRequestedByPlayer,
    billing_api::TransactionType::DepositRequestedByPlayerFailed,
    billing_api::TransactionType::DepositLinkGeneratedByPaymentProvider,
    billing_api::TransactionType::DepositLinkGenerationByPaymentProviderFailed,
    billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider,
    billing_api::TransactionType::DepositWebhookQueuedByPaymentProvider,
    billing_api::TransactionType::DepositWebhookDeclinedByPaymentProvider,
    billing_api::TransactionType::DepositCurrencyConversionFailed,
    billing_api::TransactionType::DepositLinkExpired,
    billing_api::TransactionType::DepositRefundedByPrmPersonMismatch,
    billing_api::TransactionType::DepositRefundedByPrmNonVerifiedCard,
    billing_api::TransactionType::DepositRefundedByPrmNonVerifiedAccount,
    billing_api::TransactionType::DepositWebhookAuthPending,
    billing_api::TransactionType::DepositWebhookAuthorized,
    billing_api::TransactionType::DepositWebhookRefundPending,
    billing_api::TransactionType::DepositWebhookRefunded,
    billing_api::TransactionType::DepositWebhookRefundedPartially,
    billing_api::TransactionType::DepositWebhookRefundFailed,
    billing_api::TransactionType::WithdrawalRequestedByPlayer,
    billing_api::TransactionType::WithdrawalRequestedByPlayerFailed,
    billing_api::TransactionType::WithdrawalApprovedByPrm,
    billing_api::TransactionType::WithdrawalDeclinedByPrm,
    billing_api::TransactionType::WithdrawalCancelledByPlayer,
    billing_api::TransactionType::WithdrawalRequestApprovedByPaymentProvider,
    billing_api::TransactionType::WithdrawalRequestDeclinedByPaymentProvider,
    billing_api::TransactionType::WithdrawalWebhookApprovedByPaymentProvider,
    billing_api::TransactionType::WithdrawalWebhookDeclinedByPaymentProvider,
    billing_api::TransactionType::WithdrawalConversionToPaymentProviderCurrencyFailed,
    billing_api::TransactionType::WithdrawalConversionFromPaymentProviderCurrencyFailed,
    billing_api::TransactionType::WithdrawalWebhookQueuedByPaymentProvider,
    billing_api::TransactionType::WithdrawalRequestApprovalPeriodExpired,
    billing_api::TransactionType::WithdrawalCancelledByPrm,
    billing_api::TransactionType::WithdrawalWebhookExpiredByPaymentProvider,
    billing_api::TransactionType::WithdrawalApprovedByRiskManager,
    billing_api::TransactionType::WithdrawalRejectedByRiskManager,
    billing_api::TransactionType::WithdrawalCancelledByRiskManager,
  };
}

bool isOneOf(billing_api::TransactionType type, const std::vector<billing_api::TransactionType>& types) noexcept
{
  return std::find(types.begin(), types.end(), type) != types.end();
}

} // namespace billing::transactions
