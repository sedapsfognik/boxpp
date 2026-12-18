#pragma once

#include "MoneyConfig.hpp"
#include "logic/core/ProtocolTypes.hpp"

namespace ledger::operations::casino
{

// The bonus wallet's money configs: its allowance counts in money type Allowance of the bonus's
// currency, its live markers in BonusSlot (one slot per player and currency).
MoneyConfig getAllowanceMoneyConfig(Currency currency) noexcept;
MoneyConfig getSlotMoneyConfig(Currency currency) noexcept;

} // namespace ledger::operations::casino
