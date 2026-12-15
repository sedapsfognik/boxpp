#include "BillingService.hpp"
#include "generated/cpp/settings/Settings.hpp"
#include "generated/cpp/settings/SettingsValidator.hpp"
#include "settings/BaseSettings.hpp"

#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <optional>
#include <span>
#include <string>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/adapters/json/NlohmannJsonReader.hpp>
#include <boxpp/service/BaseService.hpp>
#include <boxpp/types/ValueResult.hpp>
#include <curl/curl.h>

// Billing service entrypoint, the ledger's main(): read the settings JSON (the resources: three HTTP
// servers, the `billing` PostgreSQL pool, the `events` RabbitMQ connection, the services billing calls;
// and the `service` section, billing's own BillingSettings: rates, limits, each provider's credentials),
// validate it into a Settings model, check it against the spec (BillingService::validate) and build the
// service billing writes from it (BillingService, src/BillingService.hpp, over the generated
// BillingServiceBase): the one object that owns everything.

namespace
{

std::optional<std::string> fileText(const std::string& path) noexcept
{
  std::ifstream file(path);
  if (!file.is_open())
  {
    return std::nullopt;
  }
  return std::string((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
}

/// Builds the service and serves until shutdown. The service (and the HTTP transport its clients share) is
/// gone when this returns, before main() calls curl_global_cleanup().
bool serve(const BillingService::ValidSettings& settings) noexcept
{
  const auto service = std::make_unique<BillingService>(settings);
  return service->boxpp::BaseService::start();
}

} // namespace

int main(int argc, char** argv)
{
  const std::span<char* const> args(argv, argc > 0 ? static_cast<std::uint64_t>(argc) : 0);
  char* const* const program      = boxpp::firstOf(args);
  char* const* const settingsPath = boxpp::elementAt(args, 1);
  if (args.size() != 2 || settingsPath == nullptr || *settingsPath == nullptr)
  {
    std::cerr << "Usage: " << (program != nullptr && *program != nullptr ? *program : "billing_service") << " <settings.json>" << std::endl;
    return 1;
  }

  const std::optional<std::string> settingsJson = fileText(*settingsPath);
  if (!settingsJson)
  {
    std::cerr << "Error: could not open " << *settingsPath << std::endl;
    return 1;
  }

  const boxpp::CreateResult<Settings> settings = SettingsValidator::create<boxpp::NlohmannJsonReader>(*settingsJson);
  if (settings.error || !settings.model)
  {
    std::cerr << "Error parsing settings: " << settings.error.value_or("") << std::endl;
    return 1;
  }
  // Checked against the spec before the service exists: its resources and clients, and the `service`
  // section a BillingSettings.
  const boxpp::ValueResult<BillingService::ValidSettings> valid = BillingService::validate(settings.model);
  if (!valid.value)
  {
    std::cerr << "Error in settings: " << valid.error.value_or("") << std::endl;
    return 1;
  }
  curl_global_init(CURL_GLOBAL_ALL);
  const bool succeeded = serve(*valid.value);
  curl_global_cleanup();
  if (!succeeded)
  {
    std::cerr << "Failed to start service" << std::endl;
    return 1;
  }
  return 0;
}
