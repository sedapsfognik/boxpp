#include <boxpp/service/BaseService.hpp>
#include "generated/cpp/service/DemoService/DemoService.hpp"
#include "generated/cpp/settings/Settings.hpp"
#include "generated/cpp/settings/SettingsValidator.hpp"
#include "settings/BaseSettings.hpp"

#include <boxpp/boxpp.hpp>
#include <fstream>
#include <iostream>
#include <memory>

// Demo service entrypoint. Shows the canonical main() for any service built
// on the boxpp service runtime: read the settings JSON, validate it into a Settings model
// and hand it to the service. BaseService::start() logs the configuration,
// creates every configured subsystem (HTTP, WebSocket, RabbitMQ, Redis,
// MySQL, Telegram bot, chron scheduler), registers routes, calls onInit()
// and serves until shutdown.

int main(int argc, char* argv[])
{
  if (argc != 2)
  {
    std::cerr << "Usage: " << argv[0] << " <settings.json>" << std::endl;
    return 1;
  }

  std::string settingsPath = argv[1];
  std::ifstream settingsFile(settingsPath);
  if (!settingsFile.is_open())
  {
    std::cerr << "Error: Could not open settings file: " << settingsPath << std::endl;
    return 1;
  }

  std::string settingsJson((std::istreambuf_iterator<char>(settingsFile)), std::istreambuf_iterator<char>());

  auto [settings, readError] = SettingsValidator::create<boxpp::NlohmannJsonReader>(settingsJson);
  if (readError)
  {
    std::cerr << "Error parsing settings: " << *readError << std::endl;
    return 1;
  }

  auto service = std::make_unique<DemoService>(settings);

  if (!service->boxpp::BaseService::start())
  {
    std::cerr << "Failed to start service" << std::endl;
    return 1;
  }

  return 0;
}
