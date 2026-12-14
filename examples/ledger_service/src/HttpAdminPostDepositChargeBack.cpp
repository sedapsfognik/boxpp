#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostDepositChargeBack.hpp"

#include "ledger/operations/payments/PaymentsOperations.hpp"
#include "src/glue/Batch.hpp"
#include "src/glue/Receipts.hpp"

// POST /deposit/charge_back on the `admin` server: DepositChargedBack. The payer reversed a deposit:
// what the player still has goes back to the provider, the rest becomes the player's debt.

namespace
{
Receipt postItem(const DepositChargedBack& body) noexcept
{
  return ledger_service::receiptOfPosting(ledger::operations::deposit::chargedBack(body));
}
} // namespace

BOXPP_HTTP(LedgerService, DepositChargedBack, items)
{
  return Result::multiStatus(ledger_service::postEach(items, postItem));
}
