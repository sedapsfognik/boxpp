#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostTournamentClose.hpp"

#include "service/LedgerService.hpp"

#include <boxpp/service/EachOf.hpp>

// POST /tournament/close on the `admin` server - the tournament is over: what is left in the pool → the house.
// TournamentPoolClose: the pool's rest → house_fee_income; pool and issuer closed.

BOXPP_HTTP(LedgerService, LedgerService& service, TournamentClosed items)
{
  return Result::multiStatus(boxpp::eachOf(service, items, &LedgerService::tournamentClosed));
}
