#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCasinoBonusActivate.hpp"

#include "glue/Batch.hpp"
#include "glue/Receipts.hpp"
#include "ledger/operations/casino/CasinoOperations.hpp"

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
