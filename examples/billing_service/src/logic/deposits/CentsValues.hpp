#pragma once

#include "generated/cpp/types/Cents.hpp"
#include "generated/cpp/types/CentsOrZero.hpp"

#include <cstdint>

namespace billing::deposits
{

// Amounts computed from valid ones, typed again (strong numbers' arithmetic gives the primitive).

/// Any amount: Cents takes every value.
billing_api::Cents getAnyCents(std::int64_t value) noexcept;

/// An amount that can't be negative (a bound, a remainder, a sum of such): a negative value, which only a bug can
/// make, is 0.
billing_api::CentsOrZero getNonNegativeCents(std::int64_t value) noexcept;

} // namespace billing::deposits
