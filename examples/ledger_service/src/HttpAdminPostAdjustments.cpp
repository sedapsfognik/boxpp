#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostAdjustments.hpp"

#include "ledger/templates/other.h"
#include "src/Ledger.hpp"

// POST /adjustments on the `admin` server: a manual correction by staff, against the house's
// manual_adjustment account. The model guarantees a positive amount and a direction; the actor, the
// comment and the reason are stored on the entry for the audit.

BOXPP_HTTP(LedgerService, Adjustment, body)
{
  return ledger_service::answer(
    ledger::templates::ops::manualAdjustment(ledger_service::meta(body->reason(), body->actor(), body->comment()),
                                             body->player().value(),
                                             ledger_service::signedFunds(*body->funds(), body->direction() == ledger_api::AdjustmentDirection::Credit),
                                             body->idempotency_key().value()));
}
