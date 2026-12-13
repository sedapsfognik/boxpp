#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostTournamentCashOut.hpp"

#include "ledger/templates/other.h"
#include "src/Ledger.hpp"

// POST /tournament/cash_out on the `admin` server - the player leaves the tournament table: their chips are burned.
// TournamentCashout: player_in_play(session) → tournament_chip_issuer(t), closed.

namespace
{
Receipt post(const TournamentCashedOut& body) noexcept
{
  return ledger_service::answer(
    ledger_service::engine().post(ledger::templates::tournament::cashedOut(ledger_service::meta(ledger_api::UpdateBalanceReason::TournamentCashout),
                                                                           body.player_id().value(),
                                                                           ledger_service::unitOf(*body.money_config()),
                                                                           body.tournament_id().value(),
                                                                           body.session_id().value(),
                                                                           body.idempotency_key().value())));
}
} // namespace

BOXPP_HTTP(LedgerService, TournamentCashedOut, items)
{
  return ledger_service::each<Result>(items, post);
}
