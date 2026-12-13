#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPokerWaitlistReturn.hpp"

#include "ledger/templates/poker.h"
#include "src/Ledger.hpp"

// POST /poker/waitlist/return on the `admin` server - leave a waitlist: the whole entry → available.
// WaitlistReturn: the whole entry back to available; the entry closes.

namespace
{
Receipt post(const PokerWaitlistReturned& body) noexcept
{
  return ledger_service::answer(
    ledger_service::engine().post(ledger::templates::poker::waitlistReturned(ledger_service::meta(ledger_api::UpdateBalanceReason::WaitlistReturn),
                                                                             body.player_id().value(),
                                                                             ledger_service::unitOf(*body.money_config()),
                                                                             body.waitlist_entry_id().value(),
                                                                             body.idempotency_key().value())));
}
} // namespace

BOXPP_HTTP(LedgerService, PokerWaitlistReturned, items)
{
  return ledger_service::each<Result>(items, post);
}
