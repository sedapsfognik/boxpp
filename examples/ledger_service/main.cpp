#include "LedgerService.hpp"
#include "generated/cpp/settings/Settings.hpp"
#include "generated/cpp/settings/SettingsValidator.hpp"
#include "settings/BaseSettings.hpp"

#include <cstdint>
#include <fstream>
#include <iostream>
#include <memory>
#include <span>
#include <string>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/adapters/json/NlohmannJsonReader.hpp>
#include <boxpp/service/BaseService.hpp>

// Ledger service entrypoint — the canonical main() of a service built on the boxpp service
// runtime: read the settings JSON, validate it into a Settings model and hand it to the service
// (LedgerService, src/LedgerService.hpp, over the generated LedgerServiceBase): the one object that
// owns everything. BaseService::start() checks that the settings declare exactly the spec's
// resources, creates them (two HTTP servers, the `ledger` and `ledger_replica` PostgreSQL pools, the
// `payments` RabbitMQ connection, the scheduler), registers the routes, calls onInit() — which
// builds the ledger — and serves until shutdown.

int main(int argc, char** argv)
{
  const std::span<char* const> args(argv, argc > 0 ? static_cast<std::uint64_t>(argc) : 0);
  char* const* const program = boxpp::firstOf(args);
  char* const* const path    = boxpp::elementAt(args, 1);
  if (args.size() != 2 || path == nullptr || *path == nullptr)
  {
    std::cerr << "Usage: " << (program != nullptr && *program != nullptr ? *program : "service") << " <settings.json>" << std::endl;
    return 1;
  }

  const std::string settingsPath = *path;
  std::ifstream settingsFile(settingsPath);
  if (!settingsFile.is_open())
  {
    std::cerr << "Error: Could not open settings file: " << settingsPath << std::endl;
    return 1;
  }

  const std::string settingsJson((std::istreambuf_iterator<char>(settingsFile)), std::istreambuf_iterator<char>());

  const boxpp::CreateResult<Settings> settings = SettingsValidator::create<boxpp::NlohmannJsonReader>(settingsJson);
  if (settings.error)
  {
    std::cerr << "Error parsing settings: " << *settings.error << std::endl;
    return 1;
  }

  const auto service = std::make_unique<LedgerService>(settings.model);

  if (!service->boxpp::BaseService::start())
  {
    std::cerr << "Failed to start service" << std::endl;
    return 1;
  }

  return 0;
}
