#pragma once

#include <memory>
#include <string>

// Forward declare spdlog::logger to avoid including spdlog headers
namespace spdlog
{
class logger; // NOLINT(readability-identifier-naming): spdlog's own name
}

namespace boxpp
{

// Logger wrapper for spdlog with instance-based initialization
// Usage:
//   Logger logger(settings.logs_folder(), "my_service");
//   Use spdlog::info(), spdlog::warn(), etc. for logging (logger registers
//   itself as default)

class Logger
{
public:
  Logger(const std::string& logDirectory, const std::string& logPrefix = "service") noexcept;

  ~Logger() noexcept;

  Logger(const Logger&)            = delete;
  Logger& operator=(const Logger&) = delete;

  Logger(Logger&&)            = default;
  Logger& operator=(Logger&&) = default;

  bool isInitialized() const noexcept;

  std::shared_ptr<spdlog::logger> get() const noexcept;

private:
  std::shared_ptr<spdlog::logger> logger_;
  bool initialized_;
};

} // namespace boxpp
