#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostTournamentPrizeAward.hpp"

#include "service/LedgerService.hpp"

#include <boxpp/service/EachOf.hpp>

// POST /tournament/prize/award on the `admin` server - a prize from the pool (the house covers an overlay).
// AwardTournamentPrizes: tournament_pool(t) → available; house_overlay_expense covers what the pool lacks.

BOXPP_HTTP(LedgerService, LedgerService& service, TournamentPrizeAwarded items)
{
  return Result::multiStatus(boxpp::eachOf(service, items, &LedgerService::tournamentPrizeAwarded));
}
