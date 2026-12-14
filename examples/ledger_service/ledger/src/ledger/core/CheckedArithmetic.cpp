#include "ledger/core/CheckedArithmetic.hpp"

#include "ledger/core/AsCents.hpp"

namespace ledger::checked
{

std::optional<Cents> add(const Cents& left, const Cents& right) noexcept
{
  std::int64_t result = 0;
  return __builtin_add_overflow(left.value(), right.value(), &result) ? std::nullopt : std::optional<Cents>(asCents(result));
}

std::optional<Cents> sub(const Cents& left, const Cents& right) noexcept
{
  std::int64_t result = 0;
  return __builtin_sub_overflow(left.value(), right.value(), &result) ? std::nullopt : std::optional<Cents>(asCents(result));
}

std::optional<Cents> mul(const Cents& amount, const std::int64_t factor) noexcept
{
  std::int64_t result = 0;
  return __builtin_mul_overflow(amount.value(), factor, &result) ? std::nullopt : std::optional<Cents>(asCents(result));
}

std::optional<Cents> neg(const Cents& amount) noexcept
{
  return sub(asCents(0), amount);
}

std::optional<std::int64_t> add(const std::int64_t left, const std::int64_t right) noexcept
{
  std::int64_t result = 0;
  return __builtin_add_overflow(left, right, &result) ? std::nullopt : std::optional<std::int64_t>(result);
}

} // namespace ledger::checked
