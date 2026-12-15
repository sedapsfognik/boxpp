#pragma once

// The parts of boxpp::runService (RunService.hpp) that aren't templates: the command line, the
// messages, the process-wide libraries. Defined once in the runtime.

#include <cstdint>
#include <optional>
#include <string>

namespace boxpp::detail
{

/// The settings JSON of the file named on the command line (`<program> <settings.json>`), or nothing
/// after printing the usage (a wrong command line) or the file that can't be read to stderr.
std::optional<std::string> settingsJsonOf(std::int32_t argc, char** argv) noexcept;

/// "Error in settings: <every problem>" on stderr.
void reportRefusedSettings(const std::string& error) noexcept;

/// "Failed to start service" on stderr.
void reportStartFailure() noexcept;

/// libcurl's global state (the HTTP transport, the Telegram client), once per process, before the
/// service exists.
void initGlobalLibraries() noexcept;

/// The other half, after the service is gone.
void cleanupGlobalLibraries() noexcept;

} // namespace boxpp::detail
