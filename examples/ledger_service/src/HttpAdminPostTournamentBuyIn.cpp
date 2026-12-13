#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostTournamentBuyIn.hpp"

#include "ledger/templates/other.h"
#include "src/Ledger.hpp"

// POST /tournament/buy_in on the `admin` server - register, rebuy or add-on: buy-in → the pool, fee → the house, chips issued.
// BuyIn, Rebuy, AutoRebuy: the pool, the fee and the chips in one entry.

namespace
{
Receipt post(const TournamentBoughtIn& body) noexcept
{
  const ledger::templates::tournament::BuyInArgs buyIn{
    .player         = body.player_id().value(),
    .tournamentId   = body.tournament_id().value(),
    .entryId        = ledger_service::textOf(body.waitlist_entry_id()),
    .buyIn          = ledger_service::fundsOf(*body.buy_in()),
    .fee            = ledger_service::fundsOf(*body.fee()),
    .session        = body.session_id().value(),
    .chips          = ledger_service::fundsOf(*body.chips()),
    .idempotencyKey = body.idempotency_key().value(),
  };
  return ledger_service::answer(ledger::templates::tournament::boughtIn(ledger_service::meta(body.reason()), buyIn));
}
} // namespace

BOXPP_HTTP(LedgerService, TournamentBoughtIn, items)
{
  return ledger_service::each<Result>(items, post);
}
