#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostBalanceAdjust.hpp"

#include "ledger/operations/other/OtherOperations.hpp"
#include "src/glue/Batch.hpp"
#include "src/glue/Receipts.hpp"

// POST /balance/adjust on the `admin` server: a manual correction by staff, against the house's
// house_manual_adjustment account. The model guarantees a signed, non-zero amount; the actor, the
// comment and the reason are stored on the entry for the audit.

namespace
{
Receipt postItem(const BalanceAdjusted& body) noexcept
{
  return ledger_service::receiptOfPosting(ledger::operations::balance::adjusted(body));
}
} // namespace

BOXPP_HTTP(LedgerService, BalanceAdjusted, items)
{
  return Result::multiStatus(ledger_service::postEach(items, postItem));
}
