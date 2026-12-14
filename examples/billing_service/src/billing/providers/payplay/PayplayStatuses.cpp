#include "billing/providers/payplay/PayplayStatuses.hpp"

namespace billing::providers::payplay
{

std::optional<billing_api::TransactionType> depositRowType(billing_api::PayplayStatus status) noexcept
{
  switch (status)
  {
    case billing_api::PayplayStatus::COMPLETE:
      return billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider;
    case billing_api::PayplayStatus::INIT:
      return billing_api::TransactionType::DepositWebhookAwaitFiatSent;
    case billing_api::PayplayStatus::OPEN:
      return billing_api::TransactionType::DepositWebhookAwaitFiatReceived;
    case billing_api::PayplayStatus::DECLINED:
    case billing_api::PayplayStatus::PENDING_WITHDRAWAL:
      return std::nullopt;
  }
  return std::nullopt;
}

std::optional<billing_api::TransactionType> withdrawalRowType(billing_api::PayplayStatus status) noexcept
{
  switch (status)
  {
    case billing_api::PayplayStatus::COMPLETE:
      return billing_api::TransactionType::WithdrawalWebhookApprovedByPaymentProvider;
    case billing_api::PayplayStatus::DECLINED:
      return billing_api::TransactionType::WithdrawalWebhookDeclinedByPaymentProvider;
    case billing_api::PayplayStatus::PENDING_WITHDRAWAL:
      return billing_api::TransactionType::WithdrawalWebhookQueuedByPaymentProvider;
    case billing_api::PayplayStatus::INIT:
    case billing_api::PayplayStatus::OPEN:
      return std::nullopt;
  }
  return std::nullopt;
}

} // namespace billing::providers::payplay
