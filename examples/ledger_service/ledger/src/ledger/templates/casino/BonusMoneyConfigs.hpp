#pragma once

#include "MoneyConfig.hpp"
#include "ledger/core/ProtocolTypes.hpp"

namespace ledger::templates::casino
{

// The bonus wallet's money configs: its allowance counts in money type Allowance of the bonus's
// currency, its live markers in BonusSlot (one slot per player and currency).
MoneyConfig allowanceMoneyConfig(const MoneyConfig& moneyConfig) noexcept;
MoneyConfig slotMoneyConfig(Currency currency) noexcept;

} // namespace ledger::templates::casino
