#pragma once

#include <charconv>
#include <optional>

#include <string_view>
#include <system_error>

namespace boxpp::detail
{

/// The whole of `text` as a T, or nullopt when it isn't one: not a number, out of T's range,
/// or followed by anything else. std::from_chars, so nothing throws (std::stoi and friends do,
/// and also accept "12abc" and wrap "-1" into an unsigned).
template<typename T>
std::optional<T> numberFromText(const std::string_view text) noexcept
{
  T value{};
  const char* const end = text.data() + text.size();
  const auto [ptr, ec]  = std::from_chars(text.data(), end, value);
  if (text.empty() || ec != std::errc() || ptr != end)
  {
    return std::nullopt;
  }
  return value;
}

} // namespace boxpp::detail
