#include "billing/psps/interkassa/InterkassaClients.hpp"

#include "billing/app/Billing.hpp"
#include "generated/cpp/clients/InterkassaApiApiClient.hpp"

#include <chrono>
#include <string>

namespace billing::psps::interkassa
{

std::shared_ptr<billing_api::InterkassaApiApiClient> withdrawApiClient(Billing& billing) noexcept
{
  const std::optional<InterkassaSettings>& settings = billing.settings().psps().interkassa();
  if (!settings)
  {
    return nullptr;
  }
  return std::make_shared<billing_api::InterkassaApiApiClient>(
    billing.transport(), billing_api::InterkassaApiApiClient::JwtProvider{}, "", std::string(settings->withdrawal_api_address().value()), settings->timeout());
}

} // namespace billing::psps::interkassa
