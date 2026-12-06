#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostTournamentsPrizes.hpp"

#include "ledger/templates/other.h"
#include "src/Ledger.hpp"

// POST /tournaments/prizes on the `admin` server - a prize from the pool (the house covers an overlay).
// AwardTournamentPrizes: tournament_pool(t) → available; house_overlay_expense covers what the pool lacks.

BOXPP_HTTP(LedgerService, TournamentPrize, body)
{
  const ledger::templates::tournaments::PrizeArgs prize{
    .player       = body->player().value(),
    .tournamentId = body->tournament().value(),
    .place        = body->place().value(),
    .funds        = ledger_service::fundsOf(*body->funds()),
  };
  return ledger_service::answer(
    ledger_service::engine().post(ledger::templates::tournaments::prize(ledger_service::meta(ledger_api::UpdateBalanceReason::AwardTournamentPrizes), prize)));
}
