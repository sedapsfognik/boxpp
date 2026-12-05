#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPayroll.hpp"
#include "src/Ledger.hpp"

#include "ledger/templates/other.h"

// POST /payroll on the `admin` server - pay (or take back) money for work.
// Payroll: house_payroll_expense ↔ available.

// clang-format off
BOXPP_HTTP(LedgerService, Payroll, body)
// clang-format on
{
  const ledger::Amount amount = body->direction() == ledger_api::AdjustmentDirection::Credit ? body->amount().value() : -body->amount().value();
  return ledger_service::answer(ledger_service::engine().post(ledger::templates::promo::payroll(
    ledger_service::meta(body->reason()), body->player().value(), ledger_service::unitOf(body->currency(), body->money_type()), amount, body->idempotency_key().value())));
}
