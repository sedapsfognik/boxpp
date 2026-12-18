#pragma once

#include "Account.hpp"
#include "Plan.hpp"
#include "logic/core/BalanceView.hpp"
#include "logic/core/ProtocolTypes.hpp"

namespace ledger::operations::payments
{

// What the player owes on `debtAccount` (0 when nothing).
Cents getDebt(const BalanceView& balances, const Account& debtAccount) noexcept;

// `amount` coming from `fromAccount`, split between the player's debt (repaid first) and available
// money.
Plan creditRepayingDebt(
  const BalanceView& balances, const Account& fromAccount, const Account& debtAccount, const Account& availableAccount, const PositiveCents& amount) noexcept;

} // namespace ledger::operations::payments
