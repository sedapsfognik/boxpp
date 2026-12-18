#pragma once

#include "generated/cpp/types/DateText.hpp"

#include <chrono>
#include <optional>

namespace billing::transactions
{

// A search's day bounds (today's "<day> 00:00:00" and "<day> 23:59:59" through timestampFromString, GE:826-842).
// TODO(billing): review — changed from today: today's timestampFromString reads them with mktime, in the process's
// local time zone (bug B39); here they are UTC days.

/// The day's first second; std::nullopt for a day the calendar doesn't have (2024-02-30).
std::optional<std::chrono::system_clock::time_point> getDayStart(const billing_api::DateText& day) noexcept;

/// The day's last whole second (23:59:59), as today.
std::optional<std::chrono::system_clock::time_point> getDayEnd(const billing_api::DateText& day) noexcept;

} // namespace billing::transactions
