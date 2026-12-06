#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostTournamentsRefunds.hpp"

#include "ledger/templates/other.h"
#include "src/Ledger.hpp"

// POST /tournaments/refunds on the `admin` server - buy-in and fee back, chips burned.
// TournamentLogicErrorRestore and the tournament part of MaintenanceRestore.

BOXPP_HTTP(LedgerService, TournamentRefund, body)
{
  const ledger::templates::tournaments::RefundArgs refund{
    .player         = body->player().value(),
    .tournamentId   = body->tournament().value(),
    .buyIn          = ledger_service::fundsOf(*body->buy_in()),
    .fee            = ledger_service::fundsOf(*body->fee()),
    .chipUnit       = ledger_service::unitOf(*body->chip_config()),
    .session        = body->session().value(),
    .idempotencyKey = body->idempotency_key().value(),
  };
  return ledger_service::answer(ledger::templates::tournaments::refund(ledger_service::meta(body->reason()), refund));
}
