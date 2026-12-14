#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostTournamentCashOut.hpp"

#include "ledger/operations/other/OtherOperations.hpp"
#include "src/glue/Batch.hpp"
#include "src/glue/Receipts.hpp"

// POST /tournament/cash_out on the `admin` server - the player leaves the tournament table: their chips are burned.
// TournamentCashout: player_in_play(session) → tournament_chip_issuer(t), closed.

namespace
{
Receipt postItem(const TournamentCashedOut& body) noexcept
{
  return ledger_service::receiptOfPosting(ledger::operations::tournament::cashedOut(body));
}
} // namespace

BOXPP_HTTP(LedgerService, TournamentCashedOut, items)
{
  return Result::multiStatus(ledger_service::postEach(items, postItem));
}
