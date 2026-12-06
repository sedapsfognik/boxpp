#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPayroll.hpp"

#include "ledger/templates/other.h"
#include "src/Ledger.hpp"

// POST /payroll on the `admin` server - pay (or take back) money for work.
// Payroll: house_payroll_expense ↔ available.

BOXPP_HTTP(LedgerService, Payroll, body)
{
  return ledger_service::answer(ledger::templates::promo::payroll(
    ledger_service::meta(body->reason()), body->player().value(), ledger_service::fundsOf(*body->funds()), body->idempotency_key().value()));
}
