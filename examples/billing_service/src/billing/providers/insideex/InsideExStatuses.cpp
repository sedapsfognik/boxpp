#include "billing/providers/insideex/InsideExStatuses.hpp"

namespace billing::providers::insideex
{

std::optional<billing_api::TransactionType> depositRowType(billing_api::InsideExStatus status) noexcept
{
  switch (status)
  {
    case billing_api::InsideExStatus::DISPUTE:
      // Today's reason is DepositQueueByPp ("better reason?", ZP-4355).
      return billing_api::TransactionType::DepositWebhookDispute;
    case billing_api::InsideExStatus::PAID:
      return billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider;
    case billing_api::InsideExStatus::CANCELED:
      return billing_api::TransactionType::DepositWebhookDeclinedByPaymentProvider;
    case billing_api::InsideExStatus::PENDING:
      return billing_api::TransactionType::DepositWebhookAwaitFiatSent;
    case billing_api::InsideExStatus::PROCESSING:
      return billing_api::TransactionType::DepositWebhookAwaitFiatReceived;
    case billing_api::InsideExStatus::EXPIRED:
      return billing_api::TransactionType::DepositLinkExpired;
    case billing_api::InsideExStatus::CONFIRMED:
      return std::nullopt;
  }
  return std::nullopt;
}

std::optional<billing_api::TransactionType> withdrawalRowType(billing_api::InsideExStatus status) noexcept
{
  switch (status)
  {
    case billing_api::InsideExStatus::CONFIRMED:
      return billing_api::TransactionType::WithdrawalWebhookApprovedByPaymentProvider;
    case billing_api::InsideExStatus::CANCELED:
      return billing_api::TransactionType::WithdrawalWebhookDeclinedByPaymentProvider;
    case billing_api::InsideExStatus::PENDING:
      return billing_api::TransactionType::WithdrawalWebhookQueuedByPaymentProvider;
    case billing_api::InsideExStatus::EXPIRED:
      // TODO(billing): an expired payout writes a deposit type and returns nothing: the money stays pending
      // (bug B6); kept. Today: InsideExPp.cpp:557-561.
      return billing_api::TransactionType::DepositLinkExpired;
    case billing_api::InsideExStatus::PROCESSING:
    case billing_api::InsideExStatus::PAID:
    case billing_api::InsideExStatus::DISPUTE:
      return std::nullopt;
  }
  return std::nullopt;
}

} // namespace billing::providers::insideex
