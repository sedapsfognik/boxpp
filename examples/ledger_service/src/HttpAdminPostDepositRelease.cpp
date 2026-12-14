#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostDepositRelease.hpp"

#include "ledger/operations/payments/PaymentsOperations.hpp"
#include "src/glue/Batch.hpp"
#include "src/glue/Receipts.hpp"

// POST /deposit/release on the `admin` server: DepositReleased. PRM cleared a held deposit: the whole
// hold repays the player's debt first, the rest becomes available; the hold closes.

namespace
{
Receipt postItem(const DepositReleased& body) noexcept
{
  return ledger_service::receiptOfPosting(ledger::operations::deposit::released(body));
}
} // namespace

BOXPP_HTTP(LedgerService, DepositReleased, items)
{
  return Result::multiStatus(ledger_service::postEach(items, postItem));
}
