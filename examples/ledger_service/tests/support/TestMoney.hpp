#pragma once

#include "Funds.hpp"
#include "MoneyConfig.hpp"
#include "logic/operations/MoneyConfigs.hpp"

namespace ledger::test
{

// The money configs the tests use.
inline const MoneyConfig kEur  = operations::getMoneyConfig(MoneyType::RealMoney, Currency::EUR);
inline const MoneyConfig kUsd  = operations::getMoneyConfig(MoneyType::RealMoney, Currency::USD);
inline const MoneyConfig kPlay = operations::getMoneyConfig(MoneyType::PlayMoney, Currency::PlayMoneyChip);

// `amount` (at least 1) in `moneyConfig`.
Funds funds(const MoneyConfig& moneyConfig, std::int64_t amount) noexcept;

} // namespace ledger::test
