#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostBalanceAdjust.hpp"

#include "ledger/templates/other.h"
#include "src/Ledger.hpp"

// POST /balance/adjust on the `admin` server: a manual correction by staff, against the house's
// house_manual_adjustment account. The model guarantees a signed, non-zero amount; the actor, the
// comment and the reason are stored on the entry for the audit.

namespace
{
Receipt post(const BalanceAdjusted& body) noexcept
{
  return ledger_service::answer(ledger::templates::balance::adjusted(ledger_service::meta(body.reason(), body.actor().value(), body.comment().value()),
                                                                     body.player_id().value(),
                                                                     ledger_service::fundsOf(*body.funds()),
                                                                     body.idempotency_key().value()));
}
} // namespace

BOXPP_HTTP(LedgerService, BalanceAdjusted, items)
{
  return ledger_service::each<Result>(items, post);
}
