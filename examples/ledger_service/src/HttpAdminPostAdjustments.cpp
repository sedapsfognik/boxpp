#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostAdjustments.hpp"

#include "ledger/templates/other.h"
#include "src/Ledger.hpp"

// POST /adjustments on the `admin` server: a manual correction by staff, against the house's
// manual_adjustment account. The model guarantees a signed, non-zero amount; the actor, the
// comment and the reason are stored on the entry for the audit.

BOXPP_HTTP(LedgerService, Adjustment, body)
{
  return ledger_service::answer(ledger::templates::ops::manualAdjustment(ledger_service::meta(body->reason(), body->actor().value(), body->comment().value()),
                                                                         body->player().value(),
                                                                         ledger_service::fundsOf(*body->funds()),
                                                                         body->idempotency_key().value()));
}
