#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPokerRestore.hpp"

#include "ledger/templates/chart.h"
#include "ledger/templates/poker.h"
#include "src/Ledger.hpp"

// POST /poker/restore on the `admin` server - money a crashed game left behind → available.
// MaintenanceRestore: player_in_play(table) or player_in_waitlist(entry) → available.

namespace
{
Receipt post(const PokerRestored& body) noexcept
{
  const auto type    = body.kind() == ledger_api::HangingMoney::Table ? ledger::AccountType::PlayerInPlay : ledger::AccountType::PlayerInWaitlist;
  const auto hanging = ledger::chart::playerKey(type, body.player_id().value(), ledger_service::unitOf(*body.money_config()), body.ref().value());
  return ledger_service::answer(ledger_service::engine().post(
    ledger::templates::poker::restored(ledger_service::meta(ledger_api::UpdateBalanceReason::MaintenanceRestore), hanging, body.restore_run_id().value())));
}
} // namespace

BOXPP_HTTP(LedgerService, PokerRestored, items)
{
  return ledger_service::each<Result>(items, post);
}
