#include "psps/payplace/PayplaceClients.hpp"

#include "logic/crypto/Hashing.hpp"
#include "psps/transport/HeaderTransport.hpp"
#include "psps/transport/PspClientSettings.hpp"

#include <chrono>
#include <map>
#include <string>

namespace billing::psps::payplace
{

std::shared_ptr<billing_api::PayplaceApiApiClient>
getClientFor(const std::shared_ptr<boxpp::HttpTransport>& shared, const PayplaceSettings& settings, const PayplaceCredentials& account) noexcept
{
  const std::string credentials = account.account_id() + ":" + account.auth_api_key();

  const auto authenticated = std::make_shared<HeaderTransport>(shared,
                                                               std::map<std::string, std::string>{
                                                                 {"authorization", "Basic " + crypto::base64Encode(credentials)},
                                                               });

  return std::make_shared<billing_api::PayplaceApiApiClient>(authenticated, getPspClientSettings(settings.base_url(), std::chrono::milliseconds(10000)));
}

} // namespace billing::psps::payplace
