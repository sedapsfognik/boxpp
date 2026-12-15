#include "billing/providers/monofop/MonoFopStatusMap.hpp"

#include "generated/cpp/enums/MonoFopInvoiceStatus.hpp"
#include "generated/cpp/enums/MonoFopInvoiceStatusConversions.hpp"

#include <optional>

#include <boxpp/EnumConversions.hpp>

namespace billing::providers::monofop
{

namespace
{

// The status as Monobank spells it, and only so (fromString also reads the value's own name, "Success").
std::optional<billing_api::MonoFopInvoiceStatus> statusOf(std::string_view text) noexcept
{
  const std::optional<billing_api::MonoFopInvoiceStatus> status = boxpp::fromString<billing_api::MonoFopInvoiceStatus>(text);
  if (!status || billing_api::toStringStd(*status) != text)
  {
    return std::nullopt;
  }
  return status;
}

} // namespace

billing_api::TransactionType transactionTypeOf(std::string_view status) noexcept
{
  const std::optional<billing_api::MonoFopInvoiceStatus> known = statusOf(status);
  if (!known)
  {
    return billing_api::TransactionType::Invalid;
  }
  switch (*known)
  {
    case billing_api::MonoFopInvoiceStatus::Created:
      return billing_api::TransactionType::DepositWebhookAwaitFiatSent;
    case billing_api::MonoFopInvoiceStatus::Processing:
      return billing_api::TransactionType::DepositWebhookAwaitFiatReceived;
    case billing_api::MonoFopInvoiceStatus::Hold:
      return billing_api::TransactionType::DepositWebhookDispute;
    case billing_api::MonoFopInvoiceStatus::Reversed:
      // Today's comment: the money was returned after a success; "mostly the same as hold".
      return billing_api::TransactionType::DepositWebhookDispute;
    case billing_api::MonoFopInvoiceStatus::Success:
      return billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider;
    case billing_api::MonoFopInvoiceStatus::BillingFailure:
      return billing_api::TransactionType::DepositWebhookDeclinedByPaymentProvider;
    case billing_api::MonoFopInvoiceStatus::Expired:
      return billing_api::TransactionType::DepositLinkExpired;
  }
  return billing_api::TransactionType::Invalid;
}

bool isTrueDepositStatusOrder(billing_api::TransactionType previous, billing_api::TransactionType next) noexcept
{
  switch (next)
  {
    case billing_api::TransactionType::Invalid:
    case billing_api::TransactionType::DepositRequestedByPlayer:
      return true;
    case billing_api::TransactionType::DepositLinkGeneratedByPaymentProvider:
      return previous == billing_api::TransactionType::DepositRequestedByPlayer;
    case billing_api::TransactionType::DepositWebhookAwaitFiatSent:
      return previous == billing_api::TransactionType::DepositLinkGeneratedByPaymentProvider;
    case billing_api::TransactionType::DepositWebhookAwaitFiatReceived:
      return previous == billing_api::TransactionType::DepositWebhookAwaitFiatSent;
    case billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider:
    case billing_api::TransactionType::DepositWebhookDispute:
      return previous == billing_api::TransactionType::DepositWebhookAwaitFiatReceived;
    case billing_api::TransactionType::DepositWebhookDeclinedByPaymentProvider:
      return previous == billing_api::TransactionType::DepositWebhookAwaitFiatSent ||
             previous == billing_api::TransactionType::DepositWebhookAwaitFiatReceived || previous == billing_api::TransactionType::DepositWebhookDispute;
    case billing_api::TransactionType::DepositLinkExpired:
      return previous == billing_api::TransactionType::DepositLinkGeneratedByPaymentProvider ||
             previous == billing_api::TransactionType::DepositWebhookAwaitFiatReceived;
    default:
      return false;
  }
}

} // namespace billing::providers::monofop
