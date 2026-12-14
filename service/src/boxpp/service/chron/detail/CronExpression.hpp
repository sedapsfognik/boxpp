#pragma once

#include <ctime>
#include <optional>
#include <string>

#include <boxpp/service/chron/detail/CronField.hpp>

#include <string_view>

namespace boxpp::detail
{

/// A standard 5-field cron expression (minute hour day-of-month month day-of-week), or why the
/// text is not one. ChronScheduler runs a cron job at each UTC minute it matches.
struct CronExpression
{
  static CronExpression parse(std::string_view text) noexcept;

  /// Whether the UTC time (minute resolution) is one the expression runs at. When both the day of
  /// month and the day of week are restricted, either one matches (standard cron).
  bool matches(const std::tm& time) const noexcept;

  CronField minutes{};
  CronField hours{};
  CronField daysOfMonth{};
  CronField months{};
  CronField daysOfWeek{};
  std::optional<std::string> error{};
};

} // namespace boxpp::detail
