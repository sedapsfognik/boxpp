#pragma once

// The aggregator cancels earlier callbacks (bets, wins) of a round: their money goes back the other
// way in one entry (LedgerService::planCasinoRolledBack). One leg (RolledBack) per transfer a target made between a
// player-side account and the aggregator.

#include "Account.hpp"
#include "JournalEntryData.hpp"
#include "RolledBack.hpp"
#include "logic/core/ProtocolTypes.hpp"

#include <functional>
#include <optional>
#include <vector>

namespace ledger::operations::casino
{

// The legs of a posted casino entry (its transfers with the aggregator on one side). `accountOf`
// gives the account of a stored account id (nullopt: unknown, the transfer is skipped).
std::vector<RolledBack> getLegs(const JournalEntryData& entry, const std::function<std::optional<Account>(const AccountId&)>& accountOf) noexcept;

} // namespace ledger::operations::casino
