#pragma once

#include "Account.hpp"
#include "Funds.hpp"
#include "FundsChange.hpp"
#include "FundsOrZero.hpp"
#include "MoneyConfig.hpp"
#include "SignedFunds.hpp"
#include "logic/core/ProtocolTypes.hpp"

#include <optional>

namespace ledger::operations
{

// A money config: a money type in a currency.
MoneyConfig getMoneyConfig(MoneyType moneyType, Currency currency) noexcept;

// The money config of an amount (Funds, FundsOrZero, FundsChange, SignedFunds) or of an account.
MoneyConfig getMoneyConfig(const Funds& funds) noexcept;
MoneyConfig getMoneyConfig(const FundsOrZero& funds) noexcept;
MoneyConfig getMoneyConfig(const FundsChange& funds) noexcept;
MoneyConfig getMoneyConfig(const SignedFunds& funds) noexcept;
MoneyConfig getMoneyConfig(const Account& account) noexcept;

// Whether an optional amount is absent or in `moneyConfig`.
bool inMoneyConfig(const std::optional<Funds>& funds, const MoneyConfig& moneyConfig) noexcept;

} // namespace ledger::operations
