#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostDepositApprove.hpp"

#include "ledger/operations/payments/PaymentsOperations.hpp"
#include "src/glue/Batch.hpp"
#include "src/glue/Receipts.hpp"

// POST /deposit/approve on the `admin` server: DepositApproved. The provider approved a deposit; the
// money comes from the provider's clearing account to the player, repaying any debt first. The
// transaction plus state are the idempotency key, so a repeated webhook (or the same RabbitMQ event)
// is AlreadyPosted.

namespace
{
Receipt postItem(const DepositApproved& body) noexcept
{
  return ledger_service::receiptOfPosting(ledger::operations::deposit::approved(body));
}
} // namespace

BOXPP_HTTP(LedgerService, DepositApproved, items)
{
  return Result::multiStatus(ledger_service::postEach(items, postItem));
}
