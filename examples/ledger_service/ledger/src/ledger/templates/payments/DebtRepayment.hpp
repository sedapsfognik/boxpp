#pragma once

#include "Account.hpp"
#include "Plan.hpp"
#include "ledger/core/Amount.hpp"
#include "ledger/core/BalanceView.hpp"
#include "ledger/core/ProtocolTypes.hpp"

namespace ledger::templates::payments
{

// What the player owes on `debtAccount` (0 when nothing).
Amount debtOf(const BalanceView& balances, const Account& debtAccount) noexcept;

// `amount` coming from `fromAccount`, split between the player's debt (repaid first) and available
// money.
Plan creditRepayingDebt(
  const BalanceView& balances, const Account& fromAccount, const Account& debtAccount, const Account& availableAccount, const PositiveCents& amount) noexcept;

} // namespace ledger::templates::payments
