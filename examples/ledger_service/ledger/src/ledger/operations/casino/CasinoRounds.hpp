#pragma once

#include "CasinoRound.hpp"
#include "JournalEntryLink.hpp"
#include "ledger/core/ProtocolTypes.hpp"
#include "ledger/core/Result.hpp"

#include <vector>

namespace ledger::operations::casino
{

// A round's callback (CasinoBetPlaced, CasinoWinPaid, CasinoRolledBack: a CasinoRound) is keyed by
// the callback id and linked to the round, the callback and the bonus that owns the round, if any.
Result<IdempotencyKey> roundKey(const CasinoRound& round) noexcept;
std::vector<JournalEntryLink> roundLinks(const CasinoRound& round) noexcept;

} // namespace ledger::operations::casino
