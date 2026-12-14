#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostManagedTopUp.hpp"

#include "ledger/operations/other/OtherOperations.hpp"
#include "src/glue/Batch.hpp"
#include "src/glue/Receipts.hpp"

// POST /managed/top_up on the `admin` server - top up a house-managed player.
// ManagedPlayerTopUp: house_managed_float → available.

namespace
{
Receipt postItem(const ManagedToppedUp& body) noexcept
{
  return ledger_service::receiptOfPosting(ledger::operations::managed::toppedUp(body));
}
} // namespace

BOXPP_HTTP(LedgerService, ManagedToppedUp, items)
{
  return Result::multiStatus(ledger_service::postEach(items, postItem));
}
