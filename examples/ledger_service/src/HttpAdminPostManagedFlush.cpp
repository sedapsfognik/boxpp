#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostManagedFlush.hpp"

#include "ledger/operations/other/OtherOperations.hpp"
#include "src/glue/Batch.hpp"
#include "src/glue/Receipts.hpp"

// POST /managed/flush on the `admin` server - take all of a house-managed player's money back.
// ManagedPlayerFlushBalance: all of available → house_managed_float.

namespace
{
Receipt postItem(const ManagedFlushed& body) noexcept
{
  return ledger_service::receiptOfPosting(ledger::operations::managed::flushed(body));
}
} // namespace

BOXPP_HTTP(LedgerService, ManagedFlushed, items)
{
  return Result::multiStatus(ledger_service::postEach(items, postItem));
}
