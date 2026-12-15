#include "generated/cpp/models/settings/BillingSettingsValidator.hpp"
#include "generated/cpp/service/BillingService/BillingService.hpp"
#include "generated/cpp/settings/Settings.hpp"
#include "generated/cpp/settings/SettingsValidator.hpp"
#include "settings/BaseSettings.hpp"
#include "src/glue/BillingLifetime.hpp"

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

// Billing service entrypoint, the ledger's main() with one more file: boxpp's settings (the resources:
// three HTTP servers, the `billing` PostgreSQL pool, the `events` RabbitMQ connection) and billing's own
// (config/billing.json: rates, limits, where the ledger and account_service are, each provider's
// credentials). Both are validated into their models before anything starts.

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

} // namespace

int main(int argc, char** argv)
{
  const std::span<char* const> args(argv, argc > 0 ? static_cast<std::uint64_t>(argc) : 0);
  char* const* const program      = boxpp::firstOf(args);
  char* const* const settingsPath = boxpp::elementAt(args, 1);
  char* const* const billingPath  = boxpp::elementAt(args, 2);
  if (args.size() != 3 || settingsPath == nullptr || *settingsPath == nullptr || billingPath == nullptr || *billingPath == nullptr)
  {
    std::cerr << "Usage: " << (program != nullptr && *program != nullptr ? *program : "billing_service") << " <settings.json> <billing.json>" << std::endl;
    return 1;
  }

  const std::optional<std::string> settingsJson = fileText(*settingsPath);
  const std::optional<std::string> billingJson  = fileText(*billingPath);
  if (!settingsJson || !billingJson)
  {
    std::cerr << "Error: could not open " << (!settingsJson ? *settingsPath : *billingPath) << std::endl;
    return 1;
  }

  const boxpp::CreateResult<Settings> settings = SettingsValidator::create<boxpp::NlohmannJsonReader>(*settingsJson);
  if (settings.error || !settings.model)
  {
    std::cerr << "Error parsing settings: " << settings.error.value_or("") << std::endl;
    return 1;
  }
  const boxpp::CreateResult<BillingSettings> billing = BillingSettingsValidator::create<boxpp::NlohmannJsonReader>(*billingJson);
  if (billing.error || !billing.model)
  {
    std::cerr << "Error parsing billing settings: " << billing.error.value_or("") << std::endl;
    return 1;
  }
  billing_service::configure(*billing.model);

  curl_global_init(CURL_GLOBAL_ALL);
  const auto service   = std::make_unique<BillingService>(settings.model);
  const bool succeeded = service->boxpp::BaseService::start();
  curl_global_cleanup();
  if (!succeeded)
  {
    std::cerr << "Failed to start service" << std::endl;
    return 1;
  }
  return 0;
}
