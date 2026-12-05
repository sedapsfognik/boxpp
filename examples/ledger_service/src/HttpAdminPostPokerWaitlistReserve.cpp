#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPokerWaitlistReserve.hpp"
#include "src/Ledger.hpp"

#include "ledger/templates/poker.h"

// POST /poker/waitlist/reserve on the `admin` server - join a waitlist: available → the entry.
// WaitlistReserve: available → player_in_waitlist(entry).

// clang-format off
BOXPP_HTTP(LedgerService, WaitlistReserve, body)
// clang-format on
{
  return ledger_service::answer(ledger_service::engine().post(
    ledger::templates::poker::waitlistReserve(ledger_service::meta(ledger_api::UpdateBalanceReason::WaitlistReserve),
      body->player().value(), ledger_service::unitOf(body->currency(), body->money_type()), body->entry().value(), body->amount().value(), body->idempotency_key().value())));
}
