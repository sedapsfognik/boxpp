#pragma once

// Arithmetic on amounts that come from requests. The API accepts any int64 an amount's type
// allows, so a template that adds, negates or scales them can overflow; these answer nullopt
// instead and the template refuses the request (Invalid). The engine does the same for balances.

#include "ledger/core/Amount.hpp"

#include <optional>

namespace ledger::checked
{

std::optional<Amount> add(Amount left, Amount right) noexcept;
std::optional<Amount> sub(Amount left, Amount right) noexcept;
std::optional<Amount> mul(Amount left, Amount right) noexcept;
// -value; nullopt for the one value that has no negation (INT64_MIN).
std::optional<Amount> neg(Amount value) noexcept;

} // namespace ledger::checked
