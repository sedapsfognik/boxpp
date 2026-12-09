#include "generated/cpp/service/LedgerService/endpoints/HttpPublicGetPlayersPlayerBalances.hpp"

#include "src/Ledger.hpp"

// GET /players/{player}/balances on the `public` server. The path's player has already been
// validated as a PlayerId (a positive integer) — anything else was answered with 400.

BOXPP_HTTP(LedgerService, PlayerRef, query)
{
  const auto read = ledger_service::playerBalances(query->player());
  if (read.unavailable)
  {
    return Result::serviceUnavailable(*read.unavailable);
  }
  return Result::ok(read.model);
}
