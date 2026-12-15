#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostTournamentCashOut.hpp"

#include "LedgerService.hpp"

// POST /tournament/cash_out on the `admin` server - the player leaves the tournament table: their chips are burned.
// TournamentCashout: player_in_play(session) → tournament_chip_issuer(t), closed.

BOXPP_HTTP(LedgerService, LedgerService& service, TournamentCashedOut items)
{
  return Result::multiStatus(service.postEach(items, &LedgerService::tournamentCashedOut));
}
