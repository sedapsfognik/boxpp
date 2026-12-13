#include "generated/cpp/service/LedgerService/endpoints/HttpPublicGetPlayersPlayerIdWithdrawalRevision.hpp"

#include "src/Ledger.hpp"

// GET /players/{player}/withdrawal_revision on the `public` server: the entry of the player's
// latest withdrawal request, absent if none (HANDOVER, D-R4).

BOXPP_HTTP(LedgerService, PlayerRef, query)
{
  const auto read = ledger_service::withdrawalRevision(query->player_id());
  if (read.unavailable)
  {
    return Result::serviceUnavailable(*read.unavailable);
  }
  return Result::ok(read.model);
}
