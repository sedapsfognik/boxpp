#include "billing/psps/kvitum/KvitumStatuses.hpp"

#include "generated/cpp/enums/KvitumPaymentStatusConversions.hpp"

#include <optional>

namespace billing::psps::kvitum
{

billing_api::TransactionType depositRowType(std::string_view status) noexcept
{
  const std::optional<billing_api::KvitumPaymentStatus> known = boxpp::fromString<billing_api::KvitumPaymentStatus>(status);
  return known == billing_api::KvitumPaymentStatus::success ? billing_api::TransactionType::DepositWebhookApprovedByPaymentProvider
                                                            : billing_api::TransactionType::DepositWebhookDeclinedByPaymentProvider;
}

} // namespace billing::psps::kvitum
