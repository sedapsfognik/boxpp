#include "billing/psps/kvitum/KvitumStatuses.hpp"

#include "generated/cpp/enums/KvitumPaymentStatusConversions.hpp"

#include <optional>

namespace billing::psps::kvitum
{

billing_api::TransactionType depositRowType(std::string_view status) noexcept
{
  const std::optional<billing_api::KvitumPaymentStatus> known = boxpp::fromString<billing_api::KvitumPaymentStatus>(status);
  const bool success                                          = known.has_value() && *known == billing_api::KvitumPaymentStatus::Success;
  return success ? billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider
                 : billing_api::TransactionType::DepositWebhookDeclinedByPaymentProvider;
}

} // namespace billing::psps::kvitum
