#include "logic/transactions/ReportDays.hpp"

#include <charconv>
#include <cstdint>
#include <string>

#include <boxpp/CheckedAccess.hpp>

#include <string_view>
#include <system_error>

namespace billing::transactions
{

namespace
{

std::optional<std::uint32_t> getNumberAt(std::string_view text, std::uint64_t position, std::uint64_t length) noexcept
{
  const std::string_view part        = boxpp::slice(text, position, length);
  std::uint32_t value                = 0;
  const char* const end              = part.data() + part.size(); // NOLINT: from_chars takes a pointer range
  const std::from_chars_result parse = std::from_chars(part.data(), end, value);
  if (part.size() != length || parse.ec != std::errc{} || parse.ptr != end)
  {
    return std::nullopt;
  }

  return value;
}

} // namespace

std::optional<std::chrono::system_clock::time_point> getDayStart(const billing_api::DateText& day) noexcept
{
  const std::string_view text                 = day.value();
  const std::optional<std::uint32_t> numberAt = getNumberAt(text, 0, 4);
  const std::optional<std::uint32_t> month    = getNumberAt(text, 5, 2);
  const std::optional<std::uint32_t> date     = getNumberAt(text, 8, 2);
  if (!numberAt || !month || !date)
  {
    return std::nullopt;
  }

  // The calendar types take the standard library's own integer types (a library boundary).
  const std::chrono::year_month_day calendar{
    std::chrono::year(static_cast<int>(*numberAt)), std::chrono::month(static_cast<unsigned>(*month)), std::chrono::day(static_cast<unsigned>(*date))};
  if (!calendar.ok())
  {
    return std::nullopt;
  }

  return std::chrono::system_clock::time_point(std::chrono::sys_days(calendar));
}

std::optional<std::chrono::system_clock::time_point> getDayEnd(const billing_api::DateText& day) noexcept
{
  const std::optional<std::chrono::system_clock::time_point> dayStart = getDayStart(day);
  if (!dayStart)
  {
    return std::nullopt;
  }

  return *dayStart + std::chrono::hours(23) + std::chrono::minutes(59) + std::chrono::seconds(59);
}

} // namespace billing::transactions
