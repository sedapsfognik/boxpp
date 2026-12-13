#pragma once

// Counters in the `cache` Redis: the one door to redis++, which throws. The
// handlers call increment() and get the count or the error as a value.

#include "generated/cpp/service/DemoService/DemoService.hpp"
#include "src/storage/Counted.hpp"

#include <string>

namespace demo::storage
{

/// Adds one to the counter `key` (INCR).
Counted increment(DemoService& service, const std::string& key) noexcept;

} // namespace demo::storage
