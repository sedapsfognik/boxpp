#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPayrollPay.hpp"

#include "ledger/operations/other/OtherOperations.hpp"
#include "src/glue/Batch.hpp"
#include "src/glue/Receipts.hpp"

// POST /payroll/pay on the `admin` server - pay (or take back) money for work.
// Payroll: house_payroll_expense ↔ available.

namespace
{
Receipt postItem(const PayrollPaid& body) noexcept
{
  return ledger_service::receiptOfPosting(ledger::operations::payroll::paid(body));
}
} // namespace

BOXPP_HTTP(LedgerService, PayrollPaid, items)
{
  return Result::multiStatus(ledger_service::postEach(items, postItem));
}
