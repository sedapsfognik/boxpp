#include <limits>

#include <boxpp/service/storage/postgres/PostgresColumns.hpp>

namespace boxpp
{

std::int64_t bigintOf(const std::uint64_t value) noexcept
{
  constexpr std::uint64_t largest = std::numeric_limits<std::int64_t>::max();
  return value > largest ? std::numeric_limits<std::int64_t>::max() : static_cast<std::int64_t>(value);
}

sqlpp::value_or_null_t<sqlpp::text> textOrNull(const std::optional<std::string>& text)
{
  return text ? sqlpp::value_or_null(*text) : sqlpp::value_or_null<sqlpp::text>(sqlpp::null);
}

std::chrono::time_point<std::chrono::system_clock, std::chrono::microseconds> microsecondsNow() noexcept
{
  return std::chrono::time_point_cast<std::chrono::microseconds>(std::chrono::system_clock::now());
}

} // namespace boxpp
