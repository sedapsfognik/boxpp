#pragma once

// Rake attribution (participation rake): not money. Rake raked in money type m is attributed in
// m's rake points money type (RakePointsRealMoney for RealMoney, …), same currency, kRakePointsPerMinor
// points per minor unit. Bonuses read the points and pay money rounded once. Invariant I11 keeps
// the points issued equal to house_rake x kRakePointsPerMinor.

#include "MoneyConfig.hpp"
#include "ledger/core/Amount.hpp"

#include <optional>

namespace ledger::chart
{

inline constexpr Amount kRakePointsPerMinor = 1'000'000;

// The rake points money config of a raked money config; nullopt for a money type that is never raked.
std::optional<MoneyConfig> rakePointsMoneyConfig(const MoneyConfig& rakedMoneyConfig) noexcept;

} // namespace ledger::chart
