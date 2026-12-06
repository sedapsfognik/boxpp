#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPokerSeats.hpp"

#include "ledger/templates/poker.h"
#include "src/Ledger.hpp"

// POST /poker/seats on the `admin` server - seat a waitlisted player: the entry → the table.
// BuyIn from a waitlist entry, with the rejoin adjustment in the same entry.

BOXPP_HTTP(LedgerService, PokerSeat, body)
{
  const ledger::templates::poker::SeatArgs seat{
    .player         = body->player().value(),
    .funds          = ledger_service::fundsOf(*body->funds()),
    .entryId        = body->entry().value(),
    .tableId        = body->table().value(),
    .idempotencyKey = body->idempotency_key().value(),
  };
  return ledger_service::answer(
    ledger_service::engine().post(ledger::templates::poker::seatFromWaitlist(ledger_service::meta(ledger_api::UpdateBalanceReason::BuyIn), seat)));
}
