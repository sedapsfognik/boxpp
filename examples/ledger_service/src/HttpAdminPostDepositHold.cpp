#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostDepositHold.hpp"

#include "ledger/operations/payments/PaymentsOperations.hpp"
#include "src/glue/Batch.hpp"
#include "src/glue/Receipts.hpp"

// POST /deposit/hold on the `admin` server: DepositHeld. The deposit waits in the player's deposit
// hold for PRM review.

namespace
{
Receipt postItem(const DepositHeld& body) noexcept
{
  return ledger_service::receiptOfPosting(ledger::operations::deposit::held(body));
}
} // namespace

BOXPP_HTTP(LedgerService, DepositHeld, items)
{
  return Result::multiStatus(ledger_service::postEach(items, postItem));
}
