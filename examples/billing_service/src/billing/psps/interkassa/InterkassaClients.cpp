#include "billing/psps/interkassa/InterkassaClients.hpp"

#include "BillingService.hpp"
#include "generated/cpp/clients/InterkassaApiApiClient.hpp"

#include <chrono>
#include <string>

namespace billing::psps::interkassa
{

std::shared_ptr<billing_api::InterkassaApiApiClient> withdrawApiClient(BillingService& billing) noexcept
{
  const std::optional<InterkassaSettings>& settings = billing.serviceSettings().psps().interkassa();
  if (!settings)
  {
    return nullptr;
  }
  return std::make_shared<billing_api::InterkassaApiApiClient>(billing.clientTransport(),
                                                               billing_api::InterkassaApiApiClient::JwtProvider{},
                                                               "",
                                                               std::string(settings->withdrawal_api_address().value()),
                                                               settings->timeout());
}

} // namespace billing::psps::interkassa
