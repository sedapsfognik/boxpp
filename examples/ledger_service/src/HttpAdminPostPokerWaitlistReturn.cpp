#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPokerWaitlistReturn.hpp"
#include "src/Ledger.hpp"

#include "ledger/templates/poker.h"

// POST /poker/waitlist/return on the `admin` server - leave a waitlist: the whole entry → available.
// WaitlistReturn: the whole entry back to available; the entry closes.

// clang-format off
BOXPP_HTTP(LedgerService, WaitlistReturn, body)
// clang-format on
{
  return ledger_service::answer(ledger_service::engine().post(
    ledger::templates::poker::waitlistReturn(ledger_service::meta(ledger_api::UpdateBalanceReason::WaitlistReturn),
      body->player().value(), ledger_service::unitOf(body->currency(), body->money_type()), body->entry().value(), body->idempotency_key().value())));
}
