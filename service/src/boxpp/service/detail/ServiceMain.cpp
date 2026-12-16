#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <span>
#include <string>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/service/detail/ServiceMain.hpp>
#include <curl/curl.h>

namespace boxpp::detail
{

std::optional<std::string> settingsJsonOf(const std::int32_t argc, char** const argv) noexcept
{
  const std::span<char* const> args(argv, argc > 0 ? static_cast<std::uint64_t>(argc) : 0);
  char* const* const program = firstOf(args);
  char* const* const path    = elementAt(args, 1);
  if (args.size() != 2 || path == nullptr || *path == nullptr)
  {
    std::cerr << "Usage: " << (program != nullptr && *program != nullptr ? *program : "service") << " <settings.json>" << std::endl;
    return std::nullopt;
  }

  std::ifstream file(*path);
  if (!file.is_open())
  {
    std::cerr << "Error: Could not open settings file: " << *path << std::endl;
    return std::nullopt;
  }

  return std::string((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
}

void reportRefusedSettings(const std::string& error) noexcept
{
  std::cerr << "Error in settings: " << error << std::endl;
}

void reportStartFailure() noexcept
{
  std::cerr << "Failed to start service" << std::endl;
}

void initGlobalLibraries() noexcept
{
  curl_global_init(CURL_GLOBAL_ALL);
}

void cleanupGlobalLibraries() noexcept
{
  curl_global_cleanup();
}

} // namespace boxpp::detail
