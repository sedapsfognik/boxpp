#pragma once

#include "Funds.hpp"
#include "MoneyConfig.hpp"
#include "ledger/core/Amount.hpp"
#include "ledger/templates/MoneyConfigs.hpp"

namespace ledger::test
{

// The money configs the tests use.
inline const MoneyConfig kEur  = templates::moneyConfigOf(MoneyType::RealMoney, Currency::EUR);
inline const MoneyConfig kUsd  = templates::moneyConfigOf(MoneyType::RealMoney, Currency::USD);
inline const MoneyConfig kPlay = templates::moneyConfigOf(MoneyType::PlayMoney, Currency::PlayMoneyChip);

// `amount` (at least 1) in `moneyConfig`.
Funds funds(const MoneyConfig& moneyConfig, Amount amount) noexcept;

} // namespace ledger::test
