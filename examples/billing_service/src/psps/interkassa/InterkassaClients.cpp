#include "psps/interkassa/InterkassaClients.hpp"

#include "generated/cpp/clients/InterkassaApiApiClient.hpp"
#include "psps/transport/PspClientSettings.hpp"
#include "service/BillingService.hpp"

#include <chrono>
#include <string>

namespace billing::psps::interkassa
{

std::shared_ptr<billing_api::InterkassaApiApiClient> withdrawApiClient(BillingService& billing) noexcept
{
  const std::optional<InterkassaSettings>& settings = billing.getSettings().psps().interkassa();
  if (!settings)
  {
    return nullptr;
  }

  return std::make_shared<billing_api::InterkassaApiApiClient>(billing.clientTransport(),
                                                               getPspClientSettings(settings->withdrawal_api_address(), settings->timeout()));
}

} // namespace billing::psps::interkassa
