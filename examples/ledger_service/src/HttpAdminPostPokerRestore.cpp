#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPokerRestore.hpp"

#include "ledger/operations/poker/PokerOperations.hpp"
#include "src/glue/Batch.hpp"
#include "src/glue/Receipts.hpp"

// POST /poker/restore on the `admin` server - money a crashed game left behind → available.
// MaintenanceRestore: player_in_play(table) or player_in_waitlist(entry) → available.

namespace
{
Receipt postItem(const PokerRestored& body) noexcept
{
  return ledger_service::receiptOfPosting(ledger::operations::poker::restored(body));
}
} // namespace

BOXPP_HTTP(LedgerService, PokerRestored, items)
{
  return Result::multiStatus(ledger_service::postEach(items, postItem));
}
