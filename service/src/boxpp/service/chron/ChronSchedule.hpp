#pragma once

#include <chrono>
#include <cstdint>
#include <string>

namespace boxpp
{

/**
 * @brief How often a chron job runs: a fixed interval, or a cron expression (5 fields, minute
 * resolution, UTC).
 */
struct ChronSchedule
{
  enum class Kind
  {
    Interval,
    Cron
  };

  /// The schedule the generated endpoint header describes (`BOXPP_CHRON_ENDPOINT_<op>_EVERY_MS`,
  /// `_CRON`, `_RUN_ON_START`): a cron schedule when `cron` is a non-empty string, otherwise an
  /// interval of `everyMs` milliseconds.
  static ChronSchedule fromEndpoint(std::uint64_t everyMs, const char* cron, bool runOnStart) noexcept;

  Kind kind                          = Kind::Interval;
  std::chrono::milliseconds interval = std::chrono::milliseconds{0}; // Kind::Interval
  std::string cron                   = {};                           // Kind::Cron (5 fields, UTC)
  bool runOnStart                    = false;                        // fire once right after start()
};

} // namespace boxpp
