#include "billing/providers/gumballpay/GumBallPayStatusMap.hpp"

#include "generated/cpp/enums/GumBallPayOrderStatus.hpp"
#include "generated/cpp/enums/GumBallPayOrderStatusConversions.hpp"

#include <boxpp/EnumConversions.hpp>

namespace billing::providers::gumballpay
{

std::optional<billing_api::TransactionType> transactionTypeOf(std::string_view status) noexcept
{
  const std::optional<billing_api::GumBallPayOrderStatus> known = boxpp::fromString<billing_api::GumBallPayOrderStatus>(status);
  // Only Paynet's own spelling (fromString also reads the value's name, "Approved").
  if (!known || billing_api::toStringStd(*known) != status)
  {
    return std::nullopt;
  }
  switch (*known)
  {
    case billing_api::GumBallPayOrderStatus::Approved:
      return billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider;
    case billing_api::GumBallPayOrderStatus::Declined:
    case billing_api::GumBallPayOrderStatus::Error:
    case billing_api::GumBallPayOrderStatus::Filtered:
      return billing_api::TransactionType::DepositWebhookDeclinedByPaymentProvider;
    case billing_api::GumBallPayOrderStatus::Processing:
    case billing_api::GumBallPayOrderStatus::Unknown:
      return std::nullopt;
  }
  return std::nullopt;
}

} // namespace billing::providers::gumballpay
