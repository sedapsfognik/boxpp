#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostBalanceOpen.hpp"

#include "glue/Batch.hpp"
#include "glue/Receipts.hpp"
#include "ledger/operations/other/OtherOperations.hpp"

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
