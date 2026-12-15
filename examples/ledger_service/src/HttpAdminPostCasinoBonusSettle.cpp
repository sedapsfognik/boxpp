#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCasinoBonusSettle.hpp"

#include "glue/Batch.hpp"
#include "glue/Receipts.hpp"
#include "ledger/operations/casino/CasinoOperations.hpp"

// POST /casino/bonus/settle on the `admin` server - settle a casino bonus: completed or cancelled.
// CasinoBonusCompleted (completed) or CasinoBonusForfeiture (cancelled).

namespace
{
Receipt postItem(const CasinoBonusSettled& body) noexcept
{
  return ledger_service::receiptOfPosting(ledger::operations::casino::bonusSettled(body));
}
} // namespace

BOXPP_HTTP(LedgerService, CasinoBonusSettled, items)
{
  return Result::multiStatus(ledger_service::postEach(items, postItem));
}
