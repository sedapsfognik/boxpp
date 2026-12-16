#include "billing/psps/payplay/PayplayStatuses.hpp"

#include "generated/cpp/enums/PayplayStatusConversions.hpp"

#include <boxpp/EnumConversions.hpp>

namespace billing::psps::payplay
{

std::optional<billing_api::TransactionType> depositRowType(billing_api::PayplayStatus status) noexcept
{
  switch (status)
  {
    case billing_api::PayplayStatus::Complete:
      return billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider;
    case billing_api::PayplayStatus::Init:
      return billing_api::TransactionType::DepositWebhookAwaitFiatSent;
    case billing_api::PayplayStatus::Open:
      return billing_api::TransactionType::DepositWebhookAwaitFiatReceived;
    case billing_api::PayplayStatus::Declined:
    case billing_api::PayplayStatus::PendingWithdrawal:
      return std::nullopt;
  }

  return std::nullopt;
}

std::optional<billing_api::TransactionType> withdrawalRowType(billing_api::PayplayStatus status) noexcept
{
  switch (status)
  {
    case billing_api::PayplayStatus::Complete:
      return billing_api::TransactionType::WithdrawalWebhookApprovedByPaymentProvider;
    case billing_api::PayplayStatus::Declined:
      return billing_api::TransactionType::WithdrawalWebhookDeclinedByPaymentProvider;
    case billing_api::PayplayStatus::PendingWithdrawal:
      return billing_api::TransactionType::WithdrawalWebhookQueuedByPaymentProvider;
    case billing_api::PayplayStatus::Init:
    case billing_api::PayplayStatus::Open:
      return std::nullopt;
  }

  return std::nullopt;
}

} // namespace billing::psps::payplay
