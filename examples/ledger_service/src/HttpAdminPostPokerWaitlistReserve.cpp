#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPokerWaitlistReserve.hpp"

#include "ledger/templates/poker.h"
#include "src/Ledger.hpp"

// POST /poker/waitlist/reserve on the `admin` server - join a waitlist: available → the entry.
// WaitlistReserve: available → player_in_waitlist(entry).

namespace
{
Receipt post(const PokerWaitlistReserved& body) noexcept
{
  return ledger_service::answer(
    ledger_service::engine().post(ledger::templates::poker::waitlistReserved(ledger_service::meta(ledger_api::UpdateBalanceReason::WaitlistReserve),
                                                                             body.player_id().value(),
                                                                             body.waitlist_entry_id().value(),
                                                                             ledger_service::fundsOf(*body.funds()),
                                                                             body.idempotency_key().value())));
}
} // namespace

BOXPP_HTTP(LedgerService, PokerWaitlistReserved, items)
{
  return ledger_service::each<Result>(items, post);
}
