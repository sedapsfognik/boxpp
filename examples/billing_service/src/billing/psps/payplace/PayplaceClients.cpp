#include "billing/psps/payplace/PayplaceClients.hpp"

#include "billing/crypto/Hashing.hpp"
#include "billing/transport/HeaderTransport.hpp"
#include "billing/transport/ProviderClientSettings.hpp"

#include <chrono>
#include <map>
#include <string>

namespace billing::psps::payplace
{

std::shared_ptr<billing_api::PayplaceApiApiClient>
clientFor(const std::shared_ptr<boxpp::HttpTransport>& shared, const PayplaceSettings& settings, const PayplaceCredentials& account) noexcept
{
  const std::string credentials = account.account_id() + ":" + account.auth_api_key();
  const auto authenticated      = std::make_shared<HeaderTransport>(shared,
                                                               std::map<std::string, std::string>{
                                                                 {"authorization", "Basic " + crypto::base64Encode(credentials)},
                                                               });
  return std::make_shared<billing_api::PayplaceApiApiClient>(authenticated, providerClientSettings(settings.base_url(), std::chrono::milliseconds(10000)));
}

} // namespace billing::psps::payplace
