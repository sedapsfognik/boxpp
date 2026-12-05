#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostTournamentsPrizes.hpp"
#include "src/Ledger.hpp"

#include "ledger/templates/other.h"

// POST /tournaments/prizes on the `admin` server - a prize from the pool (the house covers an overlay).
// AwardTournamentPrizes: tournament_pool(t) → available; house_overlay_expense covers what the pool lacks.

// clang-format off
BOXPP_HTTP(LedgerService, TournamentPrize, body)
// clang-format on
{
  const ledger::templates::tournaments::PrizeArgs prize{ .player       = body->player().value(),
                                                        .unit         = ledger_service::unitOf(body->currency()),
                                                        .tournamentId = body->tournament().value(),
                                                        .place        = body->place().value(),
                                                        .amount       = body->amount().value() };
  return ledger_service::answer(
    ledger_service::engine().post(ledger::templates::tournaments::prize(ledger_service::meta(ledger_api::UpdateBalanceReason::AwardTournamentPrizes), prize)));
}
