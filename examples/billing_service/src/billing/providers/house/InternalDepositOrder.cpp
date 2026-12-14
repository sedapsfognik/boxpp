#include "billing/providers/house/InternalDepositOrder.hpp"

#include "generated/cpp/enums/TransactionTypeConversions.hpp"

namespace billing::providers::house
{

bool depositOrderAllowed(billing_api::TransactionType previous, billing_api::TransactionType next) noexcept
{
  switch (next)
  {
    case billing_api::TransactionType::DepositRequestedByPlayer:
      return true;
    case billing_api::TransactionType::DepositLinkGeneratedByPaymentProvider:
      return previous == billing_api::TransactionType::DepositRequestedByPlayer;
    case billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider:
      return previous == billing_api::TransactionType::DepositLinkGeneratedByPaymentProvider;
    default:
      return false;
  }
}

std::string depositOrderRefusal(billing_api::TransactionType previous, billing_api::TransactionType next, const boxpp::Uuid& uuid) noexcept
{
  // TODO(billing): the statuses are named as the spec names them; today's TransactionTypeTools::toString
  // spells DepositLinkExpired "ExpireDepositLink" (TransactionType.cpp:174, 275). Today: InternalPp.cpp:192-196.
  return "incorrect transaction order from " + billing_api::toStringStd(previous) + " to " + billing_api::toStringStd(next) + ": " + uuid.value();
}

} // namespace billing::providers::house
