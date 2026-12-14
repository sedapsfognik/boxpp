#pragma once

#include "ledger/core/ProtocolTypes.hpp"

#include <cstdint>

namespace ledger
{

// Any amount as a Cents, the type of a balance and of what arithmetic on money gives. Every int64 is
// a Cents, and so is every PositiveCents, CentsOrZero and NonZeroCents (their types only narrow
// Cents), so none of these can fail. Arithmetic on strong numbers gives the root primitive
// (<boxpp/types/StrongNumberArithmetic.hpp>): `asCents(balance - amount)` types the result again.
Cents asCents(std::int64_t value) noexcept;
Cents asCents(const PositiveCents& amount) noexcept;
Cents asCents(const CentsOrZero& amount) noexcept;
Cents asCents(const NonZeroCents& amount) noexcept;

} // namespace ledger
