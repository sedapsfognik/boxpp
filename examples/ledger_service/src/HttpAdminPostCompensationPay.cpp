#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCompensationPay.hpp"

#include "ledger/operations/other/OtherOperations.hpp"
#include "src/glue/Batch.hpp"
#include "src/glue/Receipts.hpp"

// POST /compensation/pay on the `admin` server - compensation: the house makes good a problem it caused.
// Compensation: house_compensation_expense → available.

namespace
{
Receipt postItem(const CompensationPaid& body) noexcept
{
  return ledger_service::receiptOfPosting(ledger::operations::compensation::paid(body));
}
} // namespace

BOXPP_HTTP(LedgerService, CompensationPaid, items)
{
  return Result::multiStatus(ledger_service::postEach(items, postItem));
}
