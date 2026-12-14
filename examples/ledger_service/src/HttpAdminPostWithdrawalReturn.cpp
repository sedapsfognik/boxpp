#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostWithdrawalReturn.hpp"

#include "ledger/operations/payments/PaymentsOperations.hpp"
#include "src/glue/Batch.hpp"
#include "src/glue/Receipts.hpp"

// POST /withdrawal/return on the `admin` server: WithdrawalReturned. Cancelled or declined: pending →
// available. The body says why (WithdrawalCancelByPlayer, WithdrawalWebhookDeclineByPp, ...).

namespace
{
Receipt postItem(const WithdrawalReturned& body) noexcept
{
  return ledger_service::receiptOfPosting(ledger::operations::withdrawal::returned(body));
}
} // namespace

BOXPP_HTTP(LedgerService, WithdrawalReturned, items)
{
  return Result::multiStatus(ledger_service::postEach(items, postItem));
}
