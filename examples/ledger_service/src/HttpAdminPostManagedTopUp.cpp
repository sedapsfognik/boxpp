#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostManagedTopUp.hpp"

#include "ledger/templates/other.h"
#include "src/Ledger.hpp"

// POST /managed/top_up on the `admin` server - top up a house-managed player.
// ManagedPlayerTopUp: house_managed_float → available.

namespace
{
Receipt post(const ManagedToppedUp& body) noexcept
{
  return ledger_service::answer(
    ledger_service::engine().post(ledger::templates::managed::toppedUp(ledger_service::meta(ledger_api::UpdateBalanceReason::ManagedPlayerTopUp),
                                                                       body.player_id().value(),
                                                                       ledger_service::fundsOf(*body.funds()),
                                                                       body.idempotency_key().value())));
}
} // namespace

BOXPP_HTTP(LedgerService, ManagedToppedUp, items)
{
  return ledger_service::each<Result>(items, post);
}
