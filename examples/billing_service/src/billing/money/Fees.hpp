#pragma once

#include "generated/cpp/models/storage/CountryTaxData.hpp"
#include "generated/cpp/models/storage/PaymentProviderData.hpp"

#include <cstdint>
#include <vector>

namespace billing::money
{

// Today's BasePp::calculateFee and calculateCountryTax (docs/source-notes/00-core-deposit-flow.md §5.2).

/// The provider's fee on `cents` (already in the provider's currency), in the same currency:
/// a deposit grosses up, amount / (1 − ratio) − amount, rounded up (or truncated when `roundUp` is
/// false, as MonoFop does for non-UAH); a withdrawal is amount − amount / (1 + ratio), always rounded
/// up. Then the fixed fee is added, except for Payplay. TODO(billing): the fixed fee is in the
/// provider's own currency and is added without converting (bug B18); kept.
std::int64_t providerFee(const PaymentProviderData& provider, std::int64_t cents, bool isDeposit, bool roundUp) noexcept;

/// A country's taxes on `cents`: each amount × ratio, rounded up (or truncated), summed.
std::int64_t countryTax(const std::vector<CountryTaxData>& taxes, std::int64_t cents, bool roundUp) noexcept;

/// One tax's part of `cents` (the same rounding), for the notifications that list each tax.
std::int64_t taxPart(const CountryTaxData& tax, std::int64_t cents, bool roundUp) noexcept;

} // namespace billing::money
