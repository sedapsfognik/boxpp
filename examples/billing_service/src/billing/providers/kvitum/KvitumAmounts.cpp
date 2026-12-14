#include "billing/providers/kvitum/KvitumAmounts.hpp"

#include <charconv>
#include <cmath>

#include <system_error>

namespace billing::providers::kvitum
{

std::int64_t pageAmount(std::int64_t convertedCents, std::int64_t feeCents) noexcept
{
  return static_cast<std::int64_t>(std::ceil(static_cast<double>(convertedCents) / 100.0 + static_cast<double>(feeCents) / 100.0));
}

std::optional<std::int64_t> paidCents(std::string_view clientPrice) noexcept
{
  double price                        = 0;
  const char* const end               = clientPrice.data() + clientPrice.size(); // NOLINT: from_chars takes a pointer range
  const std::from_chars_result parsed = std::from_chars(clientPrice.data(), end, price);
  if (clientPrice.empty() || parsed.ec != std::errc{} || parsed.ptr != end)
  {
    return std::nullopt;
  }
  const double cents = price * 100;
  // 2^63 as a double: anything at or past it doesn't fit an int64.
  static constexpr double limit = 9223372036854775808.0;
  if (!std::isfinite(cents) || std::trunc(cents) != cents || cents >= limit || cents < -limit)
  {
    return std::nullopt;
  }
  return static_cast<std::int64_t>(cents);
}

} // namespace billing::providers::kvitum
