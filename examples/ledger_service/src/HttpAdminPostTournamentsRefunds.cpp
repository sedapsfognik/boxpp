#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostTournamentsRefunds.hpp"
#include "src/Ledger.hpp"

#include "ledger/templates/other.h"

// POST /tournaments/refunds on the `admin` server - buy-in and fee back, chips burned.
// TournamentLogicErrorRestore and the tournament part of MaintenanceRestore.

// clang-format off
BOXPP_HTTP(LedgerService, TournamentRefund, body)
// clang-format on
{
  const ledger::templates::tournaments::RefundArgs refund{ .player         = body->player().value(),
                                                          .unit           = ledger_service::unitOf(body->currency()),
                                                          .tournamentId   = body->tournament().value(),
                                                          .buyIn          = body->buy_in().value(),
                                                          .fee            = body->fee().value(),
                                                          .chipUnit       = ledger_service::chipsOf(body->currency()),
                                                          .session        = body->session().value(),
                                                          .idempotencyKey = body->idempotency_key().value() };
  return ledger_service::answer(ledger_service::engine().post(ledger::templates::tournaments::refund(ledger_service::meta(body->reason()), refund)));
}
