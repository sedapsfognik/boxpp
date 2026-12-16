#include "billing/withdrawals/RealIpRule.hpp"

#include "billing/core/ServiceErrors.hpp"

namespace billing::withdrawals
{

std::optional<boxpp::ServiceError> checkRealIp(const BillingSettings& settings, const std::optional<billing_api::IpAddress>& customerIp) noexcept
{
  if (customerIp || !settings.require_real_ip())
  {
    return std::nullopt;
  }

  // TODO(billing): today's code is 24, SignUpErrorCode::EmptyXRealIp, which no billing enum has (codes
  // travel by name here); sent without a code until one is added (docs/requests/withdrawals.md).
  // Today: WithdrawalAPI.cpp:908-912, 1041-1045, 1692-1696.
  return badRequest("X-Real-Ip is empty");
}

} // namespace billing::withdrawals
