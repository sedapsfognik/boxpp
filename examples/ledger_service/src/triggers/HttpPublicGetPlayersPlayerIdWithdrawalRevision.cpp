#include "generated/cpp/service/LedgerService/endpoints/HttpPublicGetPlayersPlayerIdWithdrawalRevision.hpp"

#include "service/LedgerService.hpp"

// GET /players/{player}/withdrawal_revision on the `public` server: the entry of the player's
// latest withdrawal request, absent if none (HANDOVER, D-R4).

BOXPP_HTTP(LedgerService, LedgerService& service, PlayerRef query)
{
  return Result::of(service.getPlayerWithdrawalRevision(query->player_id()));
}
