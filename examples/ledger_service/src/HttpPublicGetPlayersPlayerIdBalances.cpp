#include "generated/cpp/service/LedgerService/endpoints/HttpPublicGetPlayersPlayerIdBalances.hpp"

#include "src/glue/LedgerReads.hpp"

// GET /players/{player}/balances on the `public` server. The path's player has already been
// validated as a PlayerId (a positive integer) — anything else was answered with 400.

BOXPP_HTTP(LedgerService, PlayerRef, query)
{
  const ledger_service::ReadAnswer<PlayerBalances> read = ledger_service::playerBalances(query->player_id());
  return read.model ? Result::ok(*read.model) : Result::serviceUnavailable(read.unavailable);
}
