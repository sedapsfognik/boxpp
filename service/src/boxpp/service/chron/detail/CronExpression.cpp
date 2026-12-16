#include <ctime>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/service/chron/detail/CronExpression.hpp>
#include <boxpp/service/chron/detail/CronField.hpp>
#include <boxpp/service/chron/detail/CronText.hpp>

#include <string_view>

namespace boxpp::detail
{

namespace
{

/// The fields of the expression: the parts between spaces, a run of spaces separating two fields.
std::vector<std::string_view> fieldsOf(const std::string_view text) noexcept
{
  std::vector<std::string_view> fields;
  for (const std::string_view part : splitCronText(text, ' '))
  {
    if (!part.empty())
    {
      fields.push_back(part);
    }
  }

  return fields;
}

} // namespace

CronExpression CronExpression::parse(const std::string_view text) noexcept
{
  const std::vector<std::string_view> fields = fieldsOf(text);
  if (fields.size() != 5)
  {
    return CronExpression{.error = std::string("expected 5 fields")};
  }

  const CronField minutes                = CronField::parse(fields.at(0), 0, 59, false);
  const CronField hours                  = CronField::parse(fields.at(1), 0, 23, false);
  const CronField daysOfMonth            = CronField::parse(fields.at(2), 1, 31, false);
  const CronField months                 = CronField::parse(fields.at(3), 1, 12, false);
  const CronField daysOfWeek             = CronField::parse(fields.at(4), 0, 6, true);
  const std::optional<std::string> error = minutes.error       ? minutes.error
                                           : hours.error       ? hours.error
                                           : daysOfMonth.error ? daysOfMonth.error
                                           : months.error      ? months.error
                                                               : daysOfWeek.error;
  return CronExpression{
    .minutes     = minutes,
    .hours       = hours,
    .daysOfMonth = daysOfMonth,
    .months      = months,
    .daysOfWeek  = daysOfWeek,
    .error       = error,
  };
}

bool CronExpression::matches(const std::tm& time) const noexcept
{
  if (!minutes.allows(time.tm_min) || !hours.allows(time.tm_hour) || !months.allows(time.tm_mon + 1))
  {
    return false;
  }

  const bool dayOfMonthMatches = daysOfMonth.allows(time.tm_mday);
  const bool dayOfWeekMatches  = daysOfWeek.allows(time.tm_wday); // 0 = Sunday
  if (daysOfMonth.restricted && daysOfWeek.restricted)
  {
    return dayOfMonthMatches || dayOfWeekMatches;
  }

  if (daysOfMonth.restricted)
  {
    return dayOfMonthMatches;
  }

  if (daysOfWeek.restricted)
  {
    return dayOfWeekMatches;
  }

  return true;
}

} // namespace boxpp::detail
