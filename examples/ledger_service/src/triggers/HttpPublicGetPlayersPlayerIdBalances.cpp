#include "generated/cpp/service/LedgerService/endpoints/HttpPublicGetPlayersPlayerIdBalances.hpp"

#include "service/LedgerService.hpp"

// GET /players/{player}/balances on the `public` server. The path's player has already been
// validated as a PlayerId (a positive integer) — anything else was answered with 400. A database
// that is down or busy is a 503.

BOXPP_HTTP(LedgerService, LedgerService& service, PlayerRef query)
{
  return Result::of(service.getPlayerBalances(query->player_id()));
}
