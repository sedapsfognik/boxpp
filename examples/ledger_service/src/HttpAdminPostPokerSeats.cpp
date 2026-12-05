#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPokerSeats.hpp"
#include "src/Ledger.hpp"

#include "ledger/templates/poker.h"

// POST /poker/seats on the `admin` server - seat a waitlisted player: the entry → the table.
// BuyIn from a waitlist entry, with the rejoin adjustment in the same entry.

// clang-format off
BOXPP_HTTP(LedgerService, PokerSeat, body)
// clang-format on
{
  const ledger::templates::poker::SeatArgs seat{ .player         = body->player().value(),
                                                .unit           = ledger_service::unitOf(body->currency(), body->money_type()),
                                                .entryId        = body->entry().value(),
                                                .tableId        = body->table().value(),
                                                .amount         = body->amount().value(),
                                                .idempotencyKey = body->idempotency_key().value() };
  return ledger_service::answer(
    ledger_service::engine().post(ledger::templates::poker::seatFromWaitlist(ledger_service::meta(ledger_api::UpdateBalanceReason::BuyIn), seat)));
}
