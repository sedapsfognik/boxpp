#pragma once

// How the database round-trip tests find their server: environment variables.

#include <cstdint>
#include <optional>
#include <string>

namespace sqlpp_it
{

/// Environment variable `name`, or `fallback` when it isn't set.
std::string env(const char* name, const char* fallback = "");

/// Environment variable `name` (or `fallback`) as a port number, or nullopt when it isn't one.
std::optional<std::uint16_t> port(const char* name, const char* fallback);

} // namespace sqlpp_it
