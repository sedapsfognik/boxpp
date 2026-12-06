#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPromotionsCompensations.hpp"

#include "ledger/templates/other.h"
#include "src/Ledger.hpp"

// POST /promotions/compensations on the `admin` server - compensation: the house makes good a problem it caused.
// Compensation: house_compensation_expense → available.

BOXPP_HTTP(LedgerService, Compensation, body)
{
  return ledger_service::answer(ledger_service::engine().post(ledger::templates::promo::compensation(
    ledger_service::meta(body->reason()), body->player().value(), ledger_service::fundsOf(*body->funds()), body->idempotency_key().value())));
}
