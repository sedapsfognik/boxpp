#include "DemoService.hpp"
#include "generated/cpp/models/DemoServiceSettingsBaseValidator.hpp"

#include <cstdint>
#include <fstream>
#include <iostream>
#include <memory>
#include <span>
#include <string>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/adapters/json/NlohmannJsonReader.hpp>
#include <boxpp/service/BaseService.hpp>

// Demo service entrypoint. Shows the canonical main() for any service built
// on the boxpp service runtime: read the settings JSON into the service's settings model
// (DemoServiceSettingsBase, generated from the spec's resources: every declared resource,
// no unknown key) and build the service the team writes from it (DemoService,
// src/DemoService.hpp, over the generated DemoServiceBase): the one object that owns
// everything. BaseService::start() logs the configuration, connects every configured
// subsystem (HTTP, WebSocket, RabbitMQ, Redis, MySQL, Telegram bot, chron scheduler),
// calls onInit(), and only then registers the routes and serves until shutdown.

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

  // The settings model, valid by construction: every resource the spec declares, the service's own
  // fields, and no key it doesn't know.
  const boxpp::CreateResult<DemoServiceSettingsBase> settings = DemoServiceSettingsBaseValidator::create<boxpp::NlohmannJsonReader>(settingsJson);
  if (!settings.ok() || !settings.model)
  {
    std::cerr << "Error in settings: " << settings.error.value_or("refused") << std::endl;
    return 1;
  }

  const auto service = std::make_unique<DemoService>(*settings.model);

  if (!service->boxpp::BaseService::start())
  {
    std::cerr << "Failed to start service" << std::endl;
    return 1;
  }

  return 0;
}
