#include "psps/transport/PspClientSettings.hpp"

#include <optional>
#include <string>

#include <boxpp/Fatal.hpp>
#include <settings/ClientSettingsValidator.hpp>

namespace billing
{

ClientSettings getPspClientSettings(const billing_api::Url& baseUrl, const std::chrono::milliseconds timeout) noexcept
{
  const boxpp::CreateResult<ClientSettings> settings = ClientSettingsValidator::create({
    .baseUrl = baseUrl.value(),
    .apiKey  = std::nullopt,
    .timeout = timeout,
  });

  if (!settings.ok() || !settings.model)
  {
    boxpp::fatal("a PSP's client settings: " + settings.error.value_or("refused"));
  }

  return *settings.model;
}

} // namespace billing
