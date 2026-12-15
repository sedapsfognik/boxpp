#pragma once

// Arithmetic that can overflow, answered as nullopt instead: on amounts that come from requests
// (the API accepts any int64 an amount's type allows, so an operation that adds, negates or scales
// them refuses an overflow as Invalid), on balances in the engine, and on the plain counters a
// operation sums (participation weights).

#include "ledger/core/ProtocolTypes.hpp"

#include <cstdint>
#include <optional>

namespace ledger::checked
{

std::optional<Cents> add(const Cents& left, const Cents& right) noexcept;
std::optional<Cents> sub(const Cents& left, const Cents& right) noexcept;
std::optional<Cents> mul(const Cents& amount, std::int64_t factor) noexcept;
// -amount; nullopt for the one value that has no negation (INT64_MIN).
std::optional<Cents> neg(const Cents& amount) noexcept;

std::optional<std::int64_t> add(std::int64_t left, std::int64_t right) noexcept;

} // namespace ledger::checked
