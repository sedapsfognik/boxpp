#include "billing/providers/test/TestTransitions.hpp"

#include "generated/cpp/enums/TransactionTypeConversions.hpp"

#include <cstdint>

namespace billing::providers::test
{

namespace
{

bool previousIs(std::optional<billing_api::TransactionType> previous, billing_api::TransactionType type) noexcept
{
  return previous.has_value() && *previous == type;
}

} // namespace

bool transitionAllowed(billing_api::TransactionType next, std::optional<billing_api::TransactionType> previous) noexcept
{
  switch (next)
  {
    case billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider:
    case billing_api::TransactionType::DepositWebhookDeclinedByPaymentProvider:
    case billing_api::TransactionType::DepositWebhookQueuedByPaymentProvider:
      return previousIs(previous, billing_api::TransactionType::DepositLinkGeneratedByPaymentProvider) ||
             previousIs(previous, billing_api::TransactionType::DepositWebhookQueuedByPaymentProvider);
    case billing_api::TransactionType::WithdrawalWebhookApprovedByPaymentProvider:
    case billing_api::TransactionType::WithdrawalWebhookDeclinedByPaymentProvider:
    case billing_api::TransactionType::WithdrawalWebhookQueuedByPaymentProvider:
    case billing_api::TransactionType::WithdrawalRequestApprovalPeriodExpired:
      return previousIs(previous, billing_api::TransactionType::WithdrawalRequestApprovedByPaymentProvider) ||
             previousIs(previous, billing_api::TransactionType::WithdrawalWebhookQueuedByPaymentProvider);
    default:
      return false;
  }
}

std::string refusedTransitionText(std::optional<billing_api::TransactionType> previous) noexcept
{
  const std::uint32_t number = previous ? billing_api::toInt(*previous) : 0;
  return "inappropriate previous transaction type state id: " + std::to_string(number);
}

} // namespace billing::providers::test
