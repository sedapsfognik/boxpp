#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostTournamentCashOut.hpp"

#include "service/LedgerService.hpp"

#include <boxpp/service/EachOf.hpp>

// POST /tournament/cash_out on the `admin` server - the player leaves the tournament table: their chips are burned.
// TournamentCashout: player_in_play(session) → tournament_chip_issuer(t), closed.

BOXPP_HTTP(LedgerService, LedgerService& service, TournamentCashedOut items)
{
  return Result::multiStatus(boxpp::eachOf(service, items, &LedgerService::tournamentCashedOut));
}
