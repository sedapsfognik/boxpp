#include "billing/money/Amounts.hpp"

#include <array>
#include <charconv>
#include <cmath>

#include <system_error>

namespace billing::money
{

namespace
{

std::optional<double> numberOf(std::string_view text) noexcept
{
  double value                       = 0;
  const char* const end              = text.data() + text.size(); // NOLINT: from_chars takes a pointer range
  const std::from_chars_result parse = std::from_chars(text.data(), end, value);
  if (parse.ec != std::errc{} || parse.ptr != end || text.empty())
  {
    return std::nullopt;
  }

  return value;
}

} // namespace

std::string decimalText(std::int64_t cents) noexcept
{
  // to_chars with a precision of 2 rounds as printf's "%.2f" does (today's format).
  std::array<char, 64> buffer{};
  const std::to_chars_result written = std::to_chars(buffer.begin(), buffer.end(), static_cast<double>(cents) / 100.0, std::chars_format::fixed, 2);
  if (written.ec != std::errc{})
  {
    return "0.00";
  }

  return std::string(buffer.begin(), written.ptr);
}

std::int64_t wholeUnitsRoundedUp(std::int64_t cents) noexcept
{
  return static_cast<std::int64_t>(std::ceil(static_cast<double>(cents) / 100.0));
}

std::optional<std::int64_t> centsTruncated(std::string_view text) noexcept
{
  const std::optional<double> value = numberOf(text);
  if (!value)
  {
    return std::nullopt;
  }

  return static_cast<std::int64_t>(*value * 100);
}

std::optional<std::int64_t> centsRounded(std::string_view text) noexcept
{
  const std::optional<double> value = numberOf(text);
  if (!value)
  {
    return std::nullopt;
  }

  return centsOfMajor(*value);
}

std::int64_t centsOfMajor(double major) noexcept
{
  return static_cast<std::int64_t>(std::lrint(major * 100));
}

} // namespace billing::money
