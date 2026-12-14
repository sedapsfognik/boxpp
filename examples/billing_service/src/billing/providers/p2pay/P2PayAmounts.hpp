#pragma once

#include <cstdint>

namespace billing::providers::p2pay
{

/// The search request's `amount`: whole hryvnias, rounded up, of the converted amount plus the fee (both
/// in UAH cents): ceil(converted / 100.0 + fee / 100.0), the two divisions summed in double as today
/// (P2PayPp.cpp:118). 41500 + 3609 → 452. TODO(billing): the same function as Kvitum's pageAmount; kept per
/// provider.
std::int64_t searchAmount(std::int64_t convertedCents, std::int64_t feeCents) noexcept;

} // namespace billing::providers::p2pay
