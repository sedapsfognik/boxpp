#pragma once

// Arithmetic on amounts that come from requests. The API accepts any int64 an amount's type
// allows, so a template that adds, negates or scales them can overflow; these answer nullopt
// instead and the template refuses the request (Invalid). The engine does the same for balances.

#include "ledger/core/Types.hpp"

#include <optional>

namespace ledger::checked
{

inline std::optional<Amount> add(const Amount a, const Amount b) noexcept
{
  Amount out = 0;
  return __builtin_add_overflow(a, b, &out) ? std::nullopt : std::optional<Amount>(out);
}

inline std::optional<Amount> sub(const Amount a, const Amount b) noexcept
{
  Amount out = 0;
  return __builtin_sub_overflow(a, b, &out) ? std::nullopt : std::optional<Amount>(out);
}

inline std::optional<Amount> mul(const Amount a, const Amount b) noexcept
{
  Amount out = 0;
  return __builtin_mul_overflow(a, b, &out) ? std::nullopt : std::optional<Amount>(out);
}

// -a; nullopt for the one value that has no negation (INT64_MIN).
inline std::optional<Amount> neg(const Amount a) noexcept
{
  return sub(0, a);
}

} // namespace ledger::checked
