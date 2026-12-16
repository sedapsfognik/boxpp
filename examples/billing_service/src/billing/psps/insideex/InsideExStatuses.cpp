#include "billing/psps/insideex/InsideExStatuses.hpp"

#include "generated/cpp/enums/InsideExStatusConversions.hpp"

#include <boxpp/EnumConversions.hpp>

namespace billing::psps::insideex
{

std::optional<billing_api::TransactionType> depositRowType(billing_api::InsideExStatus status) noexcept
{
  switch (status)
  {
    case billing_api::InsideExStatus::Dispute:
      // Today's reason is DepositQueueByPp ("better reason?", ZP-4355).
      return billing_api::TransactionType::DepositWebhookDispute;
    case billing_api::InsideExStatus::Paid:
      return billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider;
    case billing_api::InsideExStatus::Canceled:
      return billing_api::TransactionType::DepositWebhookDeclinedByPaymentProvider;
    case billing_api::InsideExStatus::Pending:
      return billing_api::TransactionType::DepositWebhookAwaitFiatSent;
    case billing_api::InsideExStatus::Processing:
      return billing_api::TransactionType::DepositWebhookAwaitFiatReceived;
    case billing_api::InsideExStatus::Expired:
      return billing_api::TransactionType::DepositLinkExpired;
    case billing_api::InsideExStatus::Confirmed:
      return std::nullopt;
  }

  return std::nullopt;
}

std::optional<billing_api::TransactionType> withdrawalRowType(billing_api::InsideExStatus status) noexcept
{
  switch (status)
  {
    case billing_api::InsideExStatus::Confirmed:
      return billing_api::TransactionType::WithdrawalWebhookApprovedByPaymentProvider;
    case billing_api::InsideExStatus::Canceled:
      return billing_api::TransactionType::WithdrawalWebhookDeclinedByPaymentProvider;
    case billing_api::InsideExStatus::Pending:
      return billing_api::TransactionType::WithdrawalWebhookQueuedByPaymentProvider;
    case billing_api::InsideExStatus::Expired:
      // TODO(billing): an expired payout writes a deposit type and returns nothing: the money stays pending
      // (bug B6); kept. Today: InsideExPp.cpp:557-561.
      return billing_api::TransactionType::DepositLinkExpired;
    case billing_api::InsideExStatus::Processing:
    case billing_api::InsideExStatus::Paid:
    case billing_api::InsideExStatus::Dispute:
      return std::nullopt;
  }

  return std::nullopt;
}

} // namespace billing::psps::insideex
