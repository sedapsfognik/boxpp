#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostTournamentRefund.hpp"

#include "ledger/operations/other/OtherOperations.hpp"
#include "src/glue/Batch.hpp"
#include "src/glue/Receipts.hpp"

// POST /tournament/refund on the `admin` server - buy-in and fee back, chips burned.
// TournamentLogicErrorRestore and the tournament part of MaintenanceRestore.

namespace
{
Receipt postItem(const TournamentRefunded& body) noexcept
{
  return ledger_service::receiptOfPosting(ledger::operations::tournament::refunded(body));
}
} // namespace

BOXPP_HTTP(LedgerService, TournamentRefunded, items)
{
  return Result::multiStatus(ledger_service::postEach(items, postItem));
}
