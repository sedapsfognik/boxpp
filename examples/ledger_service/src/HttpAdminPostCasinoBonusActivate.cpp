#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCasinoBonusActivate.hpp"

#include "ledger/operations/casino/CasinoOperations.hpp"
#include "src/glue/Batch.hpp"
#include "src/glue/Receipts.hpp"

// POST /casino/bonus/activate on the `admin` server - activate a casino bonus.
// CasinoBonusActivated: the principal, the allowance and the live markers.

namespace
{
Receipt postItem(const CasinoBonusActivated& body) noexcept
{
  return ledger_service::receiptOfPosting(ledger::operations::casino::bonusActivated(body));
}
} // namespace

BOXPP_HTTP(LedgerService, CasinoBonusActivated, items)
{
  return Result::multiStatus(ledger_service::postEach(items, postItem));
}
