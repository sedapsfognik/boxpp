#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPayrollPay.hpp"

#include "ledger/templates/other/OtherTemplates.hpp"
#include "src/glue/Batch.hpp"
#include "src/glue/Receipts.hpp"

// POST /payroll/pay on the `admin` server - pay (or take back) money for work.
// Payroll: house_payroll_expense ↔ available.

namespace
{
Receipt post(const PayrollPaid& body) noexcept
{
  return ledger_service::answer(ledger::templates::payroll::paid(body));
}
} // namespace

BOXPP_HTTP(LedgerService, PayrollPaid, items)
{
  return Result::ok(ledger_service::each(items, post));
}
