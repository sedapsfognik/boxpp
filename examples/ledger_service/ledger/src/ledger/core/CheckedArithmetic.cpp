#include "ledger/core/CheckedArithmetic.hpp"

namespace ledger::checked
{

std::optional<Amount> add(const Amount a, const Amount b) noexcept
{
  Amount out = 0;
  return __builtin_add_overflow(a, b, &out) ? std::nullopt : std::optional<Amount>(out);
}

std::optional<Amount> sub(const Amount a, const Amount b) noexcept
{
  Amount out = 0;
  return __builtin_sub_overflow(a, b, &out) ? std::nullopt : std::optional<Amount>(out);
}

std::optional<Amount> mul(const Amount a, const Amount b) noexcept
{
  Amount out = 0;
  return __builtin_mul_overflow(a, b, &out) ? std::nullopt : std::optional<Amount>(out);
}

std::optional<Amount> neg(const Amount a) noexcept
{
  return sub(0, a);
}

} // namespace ledger::checked
