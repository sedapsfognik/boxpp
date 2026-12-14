#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostDepositRefund.hpp"

#include "ledger/operations/payments/PaymentsOperations.hpp"
#include "src/glue/Batch.hpp"
#include "src/glue/Receipts.hpp"

// POST /deposit/refund on the `admin` server: DepositRefunded. PRM refunded a held deposit to the
// payer: the whole hold goes back to the provider; the hold closes. The body says why (80-82).

namespace
{
Receipt postItem(const DepositRefunded& body) noexcept
{
  return ledger_service::receiptOfPosting(ledger::operations::deposit::refunded(body));
}
} // namespace

BOXPP_HTTP(LedgerService, DepositRefunded, items)
{
  return Result::multiStatus(ledger_service::postEach(items, postItem));
}
