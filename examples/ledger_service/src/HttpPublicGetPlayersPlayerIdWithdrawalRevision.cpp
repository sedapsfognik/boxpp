#include "generated/cpp/service/LedgerService/endpoints/HttpPublicGetPlayersPlayerIdWithdrawalRevision.hpp"

#include "src/glue/LedgerReads.hpp"

// GET /players/{player}/withdrawal_revision on the `public` server: the entry of the player's
// latest withdrawal request, absent if none (HANDOVER, D-R4).

BOXPP_HTTP(LedgerService, PlayerRef, query)
{
  const ledger_service::ReadAnswer<WithdrawalRevision> read = ledger_service::withdrawalRevision(query->player_id());
  return read.model ? Result::ok(*read.model) : Result::serviceUnavailable(read.unavailable);
}
