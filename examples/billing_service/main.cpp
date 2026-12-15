#include "BillingService.hpp"
#include "generated/cpp/models/settings/BillingSettingsValidator.hpp"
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
#include <curl/curl.h>

// Billing service entrypoint, the ledger's main(): read the settings JSON (the resources: three HTTP
// servers, the `billing` PostgreSQL pool, the `events` RabbitMQ connection, the services billing calls,
// rates, limits, each PSP's credentials) into billing's settings model, BillingSettings (valid by
// construction: every resource, no unknown key), and build the service billing writes from it (BillingService, src/BillingService.hpp, over the generated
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
bool serve(const BillingSettings& settings) noexcept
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

  // The settings model, valid by construction: the resources the spec declares, the clients of the services
  // billing calls and billing's own fields, and no key it doesn't know.
  const boxpp::CreateResult<BillingSettings> settings = BillingSettingsValidator::create<boxpp::NlohmannJsonReader>(*settingsJson);
  if (!settings.ok() || !settings.model)
  {
    std::cerr << "Error in settings: " << settings.error.value_or("refused") << std::endl;
    return 1;
  }
  curl_global_init(CURL_GLOBAL_ALL);
  const bool succeeded = serve(*settings.model);
  curl_global_cleanup();
  if (!succeeded)
  {
    std::cerr << "Failed to start service" << std::endl;
    return 1;
  }
  return 0;
}
