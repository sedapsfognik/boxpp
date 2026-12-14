#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostTournamentPrizeAward.hpp"

#include "ledger/operations/other/OtherOperations.hpp"
#include "src/glue/Batch.hpp"
#include "src/glue/Receipts.hpp"

// POST /tournament/prize/award on the `admin` server - a prize from the pool (the house covers an overlay).
// AwardTournamentPrizes: tournament_pool(t) → available; house_overlay_expense covers what the pool lacks.

namespace
{
Receipt postItem(const TournamentPrizeAwarded& body) noexcept
{
  return ledger_service::receiptOfPosting(ledger::operations::tournament::prizeAwarded(body));
}
} // namespace

BOXPP_HTTP(LedgerService, TournamentPrizeAwarded, items)
{
  return Result::multiStatus(ledger_service::postEach(items, postItem));
}
