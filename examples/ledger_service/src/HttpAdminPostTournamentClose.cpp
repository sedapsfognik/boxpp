#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostTournamentClose.hpp"

#include "LedgerService.hpp"

// POST /tournament/close on the `admin` server - the tournament is over: what is left in the pool → the house.
// TournamentPoolClose: the pool's rest → house_fee_income; pool and issuer closed.

BOXPP_HTTP(LedgerService, LedgerService& service, TournamentClosed items)
{
  return Result::multiStatus(service.postEach(items, &LedgerService::tournamentClosed));
}
