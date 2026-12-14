#pragma once

#include "Account.hpp"
#include "CasinoRound.hpp"
#include "JournalEntryLink.hpp"
#include "MoneyConfig.hpp"
#include "ledger/core/ProtocolTypes.hpp"
#include "ledger/core/Result.hpp"

#include <vector>

namespace ledger::operations::casino
{

// A round's callback (CasinoBetPlaced, CasinoWinPaid, CasinoRolledBack: a CasinoRound) is keyed by
// the callback id and linked to the round, the callback and the bonus that owns the round, if any.
Result<IdempotencyKey> roundKey(const CasinoRound& round) noexcept;
std::vector<JournalEntryLink> roundLinks(const CasinoRound& round) noexcept;

// The aggregator's clearing account a round books to: one of its shards, from the round id, so the
// round's bet, win and rollback meet on one account and a busy aggregator's callbacks don't queue
// on one row.
Account roundClearingAccount(const CasinoRound& round, const MoneyConfig& moneyConfig) noexcept;

} // namespace ledger::operations::casino
