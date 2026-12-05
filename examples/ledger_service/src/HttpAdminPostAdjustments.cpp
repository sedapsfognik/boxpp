#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostAdjustments.hpp"
#include "src/Ledger.hpp"

#include "ledger/templates/other.h"

// POST /adjustments on the `admin` server: a manual correction by staff, against the house's
// manual_adjustment account. The model guarantees a positive amount and a direction; the actor, the
// comment and the reason are stored on the entry for the audit.

// clang-format off
BOXPP_HTTP(LedgerService, Adjustment, body)
// clang-format on
{
  const ledger::Amount amount = body->direction() == ledger_api::AdjustmentDirection::Credit ? body->amount().value() : -body->amount().value();
  return ledger_service::answer(ledger_service::engine().post(
    ledger::templates::ops::manualAdjustment(ledger_service::meta(body->reason(), body->actor(), body->comment()),
                                             body->player().value(),
                                             ledger_service::unitOf(body->currency()),
                                             amount,
                                             body->idempotency_key().value())));
}
