#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPromotionsCompensations.hpp"
#include "src/Ledger.hpp"

#include "ledger/templates/other.h"

// POST /promotions/compensations on the `admin` server - compensation: the house makes good a problem it caused.
// Compensation: house_compensation_expense → available.

// clang-format off
BOXPP_HTTP(LedgerService, Compensation, body)
// clang-format on
{
  return ledger_service::answer(ledger_service::engine().post(
    ledger::templates::promo::compensation(ledger_service::meta(body->reason()), body->player().value(), ledger_service::unitOf(body->currency(), body->money_type()),
      body->amount().value(), body->idempotency_key().value())));
}
