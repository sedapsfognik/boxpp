#pragma once

#include <cstdint>
#include <optional>

#include <string_view>

namespace billing::providers::kvitum
{

// Kvitum's amounts, computed the way today's KvitumPp does.

/// The page's `amount`: whole hryvnias, rounded up, of the converted amount plus the fee (both in UAH
/// cents): ceil(converted / 100.0 + fee / 100.0), the two divisions summed in double as today
/// (KvitumPp.cpp:281). 41500 + 4105 → 457.
std::int64_t pageAmount(std::int64_t convertedCents, std::int64_t feeCents) noexcept;

/// A callback's `client_price` (decimal text, "332.0") in cents the way today's code reads it:
/// lexical_cast<money_t>(lexical_cast<double>(text) * 100) (KvitumPp.cpp:76), which refuses a product
/// that isn't a whole number. std::nullopt when the text isn't a number or the product isn't whole.
/// TODO(billing): kopecks a double can't hold exactly ("1.15" × 100 = 114.99999999999999) are refused, so
/// such a deposit is never credited (bug 3); kept. Today: KvitumPp.cpp:76.
std::optional<std::int64_t> paidCents(std::string_view clientPrice) noexcept;

} // namespace billing::providers::kvitum
