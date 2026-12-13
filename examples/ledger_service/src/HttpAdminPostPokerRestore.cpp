#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPokerRestore.hpp"

#include "ledger/templates/poker.h"
#include "src/Ledger.hpp"

// POST /poker/restore on the `admin` server - money a crashed game left behind → available.
// MaintenanceRestore: player_in_play(table) or player_in_waitlist(entry) → available.

namespace
{
Receipt post(const PokerRestored& body) noexcept
{
  return ledger_service::answer(ledger::templates::poker::restored(ledger_service::meta(ledger_api::UpdateBalanceReason::MaintenanceRestore), body));
}
} // namespace

BOXPP_HTTP(LedgerService, PokerRestored, items)
{
  return ledger_service::each<Result>(items, post);
}
