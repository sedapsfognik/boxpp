#pragma once

// Arithmetic on amounts that come from requests. The API accepts any int64 an amount's type
// allows, so a template that adds, negates or scales them can overflow; these answer nullopt
// instead and the template refuses the request (Invalid). The engine does the same for balances.

#include "ledger/core/Amount.hpp"

#include <optional>

namespace ledger::checked
{

std::optional<Amount> add(Amount a, Amount b) noexcept;
std::optional<Amount> sub(Amount a, Amount b) noexcept;
std::optional<Amount> mul(Amount a, Amount b) noexcept;
// -a; nullopt for the one value that has no negation (INT64_MIN).
std::optional<Amount> neg(Amount a) noexcept;

} // namespace ledger::checked
