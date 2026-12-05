#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostTournamentsCashouts.hpp"
#include "src/Ledger.hpp"

#include "ledger/templates/other.h"

// POST /tournaments/cashouts on the `admin` server - the player leaves the tournament table: their chips are burned.
// TournamentCashout: player_in_play(session) → tournament_chip_issuer(t), closed.

// clang-format off
BOXPP_HTTP(LedgerService, TournamentCashout, body)
// clang-format on
{
  return ledger_service::answer(ledger_service::engine().post(
    ledger::templates::tournaments::burnChips(ledger_service::meta(ledger_api::UpdateBalanceReason::TournamentCashout), body->player().value(), ledger_service::chipsOf(body->currency()),
      body->tournament().value(), body->session().value(), body->idempotency_key().value())));
}
