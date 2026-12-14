#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostWithdrawalRequest.hpp"

#include "ledger/operations/payments/PaymentsOperations.hpp"
#include "src/glue/Batch.hpp"
#include "src/glue/Receipts.hpp"

// POST /withdrawal/request on the `admin` server: WithdrawalRequested. Available → pending withdrawal.
// Each step of a withdrawal is its own entry, keyed by the transaction and the step.

namespace
{
Receipt postItem(const WithdrawalRequested& body) noexcept
{
  return ledger_service::receiptOfPosting(ledger::operations::withdrawal::requested(body));
}
} // namespace

BOXPP_HTTP(LedgerService, WithdrawalRequested, items)
{
  return Result::multiStatus(ledger_service::postEach(items, postItem));
}
