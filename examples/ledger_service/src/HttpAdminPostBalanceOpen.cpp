#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostBalanceOpen.hpp"

#include "ledger/operations/other/OtherOperations.hpp"
#include "src/glue/Batch.hpp"
#include "src/glue/Receipts.hpp"

// POST /balance/open on the `admin` server - a balance that comes from outside the ledger's history.
// BalanceOpened (Initial, PresavedBalance): house_opening_balance → available.

namespace
{
Receipt postItem(const BalanceOpened& body) noexcept
{
  return ledger_service::receiptOfPosting(ledger::operations::balance::opened(body));
}
} // namespace

BOXPP_HTTP(LedgerService, BalanceOpened, items)
{
  return Result::multiStatus(ledger_service::postEach(items, postItem));
}
