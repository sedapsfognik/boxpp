#pragma once

// The text helpers of cron parsing (CronExpression, CronField).

#include <vector>

#include <string_view>

namespace boxpp::detail
{

/// `text` without the ASCII whitespace at both ends.
std::string_view trimmedCronText(std::string_view text) noexcept;

/// The parts of `text` between `separator`s, each trimmed (empty parts kept).
std::vector<std::string_view> splitCronText(std::string_view text, char separator) noexcept;

} // namespace boxpp::detail
