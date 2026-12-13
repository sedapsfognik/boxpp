#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostTournamentPrizeAward.hpp"

#include "ledger/templates/other.h"
#include "src/Ledger.hpp"

// POST /tournament/prize/award on the `admin` server - a prize from the pool (the house covers an overlay).
// AwardTournamentPrizes: tournament_pool(t) → available; house_overlay_expense covers what the pool lacks.

namespace
{
Receipt post(const TournamentPrizeAwarded& body) noexcept
{
  const ledger::templates::tournament::PrizeArgs prize{
    .player       = body.player_id().value(),
    .tournamentId = body.tournament_id().value(),
    .place        = body.prize_id().value(),
    .funds        = ledger_service::fundsOf(*body.funds()),
  };
  return ledger_service::answer(ledger_service::engine().post(
    ledger::templates::tournament::prizeAwarded(ledger_service::meta(ledger_api::UpdateBalanceReason::AwardTournamentPrizes), prize)));
}
} // namespace

BOXPP_HTTP(LedgerService, TournamentPrizeAwarded, items)
{
  return ledger_service::each<Result>(items, post);
}
