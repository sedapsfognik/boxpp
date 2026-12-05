#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostAdjustments.hpp"
#include "src/Ledger.hpp"

#include "ledger/templates/other.h"

using boxpp::HttpResult;

// POST /adjustments on the `admin` server: a manual correction by staff, against the house's
// manual_adjustment account. The actor and the comment are stored on the entry for the audit.

// clang-format off
BOXPP_HTTP(LedgerService, Adjustment, body)
// clang-format on
{
  if (body->amount() == 0)
    return HttpResult<Receipt>(Pistache::Http::Code::Bad_Request, "[amount] an adjustment is never 0");
  return ledger_service::answer(
    [&]
    {
      return ledger_service::engine().post(ledger::templates::ops::manualAdjustment(
        ledger_service::meta(ledger_service::reason::Adjustment, body->actor(), body->comment()),
        body->player().value(),
        ledger_service::unitOf(body->currency()),
        body->amount(),
        body->idempotency_key().value()));
    });
}
