#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostTournamentPrizeAward.hpp"

#include "ledger/templates/other/OtherTemplates.hpp"
#include "src/Ledger.hpp"

// POST /tournament/prize/award on the `admin` server - a prize from the pool (the house covers an overlay).
// AwardTournamentPrizes: tournament_pool(t) → available; house_overlay_expense covers what the pool lacks.

namespace
{
Receipt post(const TournamentPrizeAwarded& body) noexcept
{
  return ledger_service::answer(ledger::templates::tournament::prizeAwarded(body));
}
} // namespace

BOXPP_HTTP(LedgerService, TournamentPrizeAwarded, items)
{
  return ledger_service::each<Result>(items, post);
}
