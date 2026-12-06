#include "generated/cpp/service/LedgerService/endpoints/HttpPublicGetPlayersPlayerWithdrawalRevision.hpp"

#include "src/Ledger.hpp"

// GET /players/{player}/withdrawal_revision on the `public` server: the entry of the player's
// latest withdrawal request, 0 if none (HANDOVER, D-R4).

BOXPP_HTTP(LedgerService, PlayerRef, query)
{
  return ledger_service::withdrawalRevision(query->player().value());
}
