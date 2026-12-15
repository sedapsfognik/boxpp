#include "billing/transport/ProviderClientSettings.hpp"

#include <optional>
#include <string>

#include <boxpp/Fatal.hpp>
#include <settings/ClientSettingsValidator.hpp>

namespace billing
{

ClientSettings providerClientSettings(const billing_api::Url& baseUrl, const std::chrono::milliseconds timeout) noexcept
{
  const boxpp::CreateResult<ClientSettings> settings = ClientSettingsValidator::create({
    .base_url = baseUrl.value(),
    .api_key  = std::nullopt,
    .timeout  = timeout,
  });
  if (!settings.ok() || !settings.model)
  {
    boxpp::fatal("a provider's client settings: " + settings.error.value_or("refused"));
  }
  return *settings.model;
}

} // namespace billing
