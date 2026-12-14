#include "ledger/core/CheckedArithmetic.hpp"

namespace ledger::checked
{

std::optional<Amount> add(const Amount left, const Amount right) noexcept
{
  Amount result = 0;
  return __builtin_add_overflow(left, right, &result) ? std::nullopt : std::optional<Amount>(result);
}

std::optional<Amount> sub(const Amount left, const Amount right) noexcept
{
  Amount result = 0;
  return __builtin_sub_overflow(left, right, &result) ? std::nullopt : std::optional<Amount>(result);
}

std::optional<Amount> mul(const Amount left, const Amount right) noexcept
{
  Amount result = 0;
  return __builtin_mul_overflow(left, right, &result) ? std::nullopt : std::optional<Amount>(result);
}

std::optional<Amount> neg(const Amount value) noexcept
{
  return sub(0, value);
}

} // namespace ledger::checked
