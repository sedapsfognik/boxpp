#pragma once

#include <memory>
#include <string>

// spdlog::logger is only named here, so a file that includes this header does not compile spdlog.
namespace spdlog
{
class logger; // NOLINT(readability-identifier-naming): spdlog's own name
}

namespace boxpp
{

/// The service's spdlog logger: a rotating file in `logDirectory` (10 MB, 3 files) and the
/// console. It registers itself as spdlog's default logger, so the service logs with
/// spdlog::info(), spdlog::warn(), … BaseService makes one from its settings.
class Logger
{
public:
  Logger(const std::string& logDirectory, const std::string& logPrefix = "service") noexcept;

  ~Logger() noexcept;

  Logger(const Logger&)            = delete;
  Logger& operator=(const Logger&) = delete;

  Logger(Logger&&) noexcept            = default;
  Logger& operator=(Logger&&) noexcept = default;

  bool isInitialized() const noexcept;

  std::shared_ptr<spdlog::logger> get() const noexcept;

private:
  std::shared_ptr<spdlog::logger> logger_;
  bool initialized_;
};

} // namespace boxpp
