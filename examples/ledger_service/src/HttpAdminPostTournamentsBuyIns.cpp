#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostTournamentsBuyIns.hpp"

#include "ledger/templates/other.h"
#include "src/Ledger.hpp"

// POST /tournaments/buy_ins on the `admin` server - register: buy-in → the pool, fee → the house, chips issued.
// BuyIn on a tournament table: the pool, the fee and the chips in one entry.

BOXPP_HTTP(LedgerService, TournamentBuyIn, body)
{
  const ledger::templates::tournaments::BuyInArgs buyIn{
    .player         = body->player().value(),
    .tournamentId   = body->tournament().value(),
    .entryId        = ledger_service::textOf(body->entry()),
    .buyIn          = ledger_service::fundsOf(*body->buy_in()),
    .fee            = ledger_service::fundsOf(*body->fee()),
    .session        = body->session().value(),
    .chips          = ledger_service::fundsOf(*body->chips()),
    .idempotencyKey = body->idempotency_key().value(),
  };
  return ledger_service::answer(ledger::templates::tournaments::buyIn(ledger_service::meta(ledger_api::UpdateBalanceReason::BuyIn), buyIn));
}
