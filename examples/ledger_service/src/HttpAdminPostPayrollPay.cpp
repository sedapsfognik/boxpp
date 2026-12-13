#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPayrollPay.hpp"

#include "ledger/templates/other.h"
#include "src/Ledger.hpp"

// POST /payroll/pay on the `admin` server - pay (or take back) money for work.
// Payroll: house_payroll_expense ↔ available.

namespace
{
Receipt post(const PayrollPaid& body) noexcept
{
  return ledger_service::answer(ledger::templates::payroll::paid(
    ledger_service::meta(body.reason()), body.player_id().value(), ledger_service::fundsOf(*body.funds()), body.idempotency_key().value()));
}
} // namespace

BOXPP_HTTP(LedgerService, PayrollPaid, items)
{
  return ledger_service::each<Result>(items, post);
}
