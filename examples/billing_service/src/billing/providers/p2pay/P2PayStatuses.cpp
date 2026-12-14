#include "billing/providers/p2pay/P2PayStatuses.hpp"

#include "generated/cpp/enums/P2PayStatusConversions.hpp"

#include <optional>

namespace billing::providers::p2pay
{

billing_api::TransactionType depositRowType(std::string_view status) noexcept
{
  const std::optional<billing_api::P2PayStatus> known = boxpp::fromString<billing_api::P2PayStatus>(status);
  if (!known)
  {
    return billing_api::TransactionType::DepositWebhookDeclinedByPaymentProvider;
  }
  switch (*known)
  {
    case billing_api::P2PayStatus::DONE:
      return billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider;
    case billing_api::P2PayStatus::AWAIT_FIAT_SENT:
      return billing_api::TransactionType::DepositWebhookAwaitFiatSent;
    case billing_api::P2PayStatus::AWAIT_FIAT_RECEIVED:
      return billing_api::TransactionType::DepositWebhookAwaitFiatReceived;
    case billing_api::P2PayStatus::DISPUTE:
      return billing_api::TransactionType::DepositWebhookDispute;
  }
  return billing_api::TransactionType::DepositWebhookDeclinedByPaymentProvider;
}

} // namespace billing::providers::p2pay
