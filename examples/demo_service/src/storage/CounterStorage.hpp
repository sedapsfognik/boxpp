#pragma once

// Counters in the `cache` Redis: the one door to redis++, which throws. The
// handlers call increment() and get the count or the error as a value.

#include "generated/cpp/service/DemoService/DemoService.hpp"

#include <cstdint>
#include <optional>
#include <string>

namespace demo::storage
{

/// A counter's new value, or why Redis couldn't give it.
struct Counted
{
  std::int64_t value               = 0;
  std::optional<std::string> error = std::nullopt;
};

/// Adds one to the counter `key` (INCR).
Counted increment(DemoService& service, const std::string& key) noexcept;

} // namespace demo::storage
