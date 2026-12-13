#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostTournamentRefund.hpp"

#include "ledger/templates/other.h"
#include "src/Ledger.hpp"

// POST /tournament/refund on the `admin` server - buy-in and fee back, chips burned.
// TournamentLogicErrorRestore and the tournament part of MaintenanceRestore.

namespace
{
Receipt post(const TournamentRefunded& body) noexcept
{
  const ledger::templates::tournament::RefundArgs refund{
    .player         = body.player_id().value(),
    .tournamentId   = body.tournament_id().value(),
    .buyIn          = ledger_service::fundsOf(*body.buy_in()),
    .fee            = ledger_service::fundsOf(*body.fee()),
    .chipUnit       = ledger_service::unitOf(*body.chip_config()),
    .session        = body.session_id().value(),
    .idempotencyKey = body.idempotency_key().value(),
  };
  return ledger_service::answer(ledger::templates::tournament::refunded(ledger_service::meta(body.reason()), refund));
}
} // namespace

BOXPP_HTTP(LedgerService, TournamentRefunded, items)
{
  return ledger_service::each<Result>(items, post);
}
