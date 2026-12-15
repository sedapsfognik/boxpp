#include "ledger/core/AsCents.hpp"

#include "ledger/core/ExpectValid.hpp"

namespace ledger
{

Cents asCents(const std::int64_t value) noexcept
{
  return expectValid(Cents::create(value), "an int64 as a Cents");
}

Cents asCents(const PositiveCents& amount) noexcept
{
  return asCents(amount.value());
}

Cents asCents(const CentsOrZero& amount) noexcept
{
  return asCents(amount.value());
}

Cents asCents(const NonZeroCents& amount) noexcept
{
  return asCents(amount.value());
}

} // namespace ledger
