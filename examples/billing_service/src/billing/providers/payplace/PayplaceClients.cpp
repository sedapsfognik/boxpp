#include "billing/providers/payplace/PayplaceClients.hpp"

#include "billing/crypto/Hashing.hpp"
#include "billing/transport/HeaderTransport.hpp"

#include <chrono>
#include <map>
#include <string>

namespace billing::providers::payplace
{

std::shared_ptr<billing_api::PayplaceApiApiClient>
clientFor(const std::shared_ptr<boxpp::HttpTransport>& shared, const PayplaceSettings& settings, const PayplaceCredentials& account) noexcept
{
  const std::string credentials = account.account_id() + ":" + account.auth_api_key();
  const auto authenticated      = std::make_shared<HeaderTransport>(shared,
                                                               std::map<std::string, std::string>{
                                                                 {"Authorization", "Basic " + crypto::base64Encode(credentials)},
                                                               });
  return std::make_shared<billing_api::PayplaceApiApiClient>(
    authenticated, billing_api::PayplaceApiApiClient::JwtProvider{}, "", std::string(settings.base_url().value()), std::chrono::milliseconds(10000));
}

} // namespace billing::providers::payplace
