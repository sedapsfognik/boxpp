#pragma once

#include <chrono>

namespace boxpp
{

/// The milliseconds from `start` to now: how long a handler ran, for debug_data and the logs.
double millisecondsSince(std::chrono::steady_clock::time_point start) noexcept;

} // namespace boxpp
