#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostTournamentsBuyIns.hpp"
#include "src/Ledger.hpp"

#include "ledger/templates/other.h"

// POST /tournaments/buy_ins on the `admin` server - register: buy-in → the pool, fee → the house, chips issued.
// BuyIn on a tournament table: the pool, the fee and the chips in one entry.

// clang-format off
BOXPP_HTTP(LedgerService, TournamentBuyIn, body)
// clang-format on
{
  const ledger::templates::tournaments::BuyInArgs buyIn{ .player         = body->player().value(),
                                                        .unit           = ledger_service::unitOf(body->currency()),
                                                        .tournamentId   = body->tournament().value(),
                                                        .entryId        = body->entry(),
                                                        .buyIn          = body->buy_in().value(),
                                                        .fee            = body->fee().value(),
                                                        .chipUnit       = ledger_service::chipsOf(body->currency()),
                                                        .session        = body->session().value(),
                                                        .chips          = body->chips().value(),
                                                        .idempotencyKey = body->idempotency_key().value() };
  return ledger_service::answer(
    ledger_service::engine().post(ledger::templates::tournaments::buyIn(ledger_service::meta(ledger_api::UpdateBalanceReason::BuyIn), buyIn)));
}
