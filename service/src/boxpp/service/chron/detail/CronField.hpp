#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include <string_view>

namespace boxpp::detail
{

/// One field of a cron expression (minute, hour, day of month, month or day of week) as the values
/// it allows, or why it is not one. ChronScheduler parses a job's cron expression into five.
struct CronField
{
  /// Parses `text` into the values it allows in [lowest, highest]. Supports:
  ///   *           any value
  ///   */n         every n-th value across the whole range
  ///   a           single value
  ///   a-b         inclusive range
  ///   a-b/n       inclusive range, every n-th
  ///   a/n         a..highest, every n-th
  ///   x,y,z       comma-separated list of any of the above
  /// For the day of week, 7 is 0 (both mean Sunday).
  static CronField parse(std::string_view text, std::int32_t lowest, std::int32_t highest, bool isDayOfWeek) noexcept;

  /// Whether `value` is allowed.
  bool allows(std::int32_t value) const noexcept;

  std::uint64_t allowed = 0;     ///< bit i set: value i is allowed
  bool restricted       = false; ///< anything but a bare "*"
  std::optional<std::string> error;
};

} // namespace boxpp::detail
