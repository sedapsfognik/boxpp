#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPokerRestores.hpp"

#include "ledger/templates/chart.h"
#include "ledger/templates/poker.h"
#include "src/Ledger.hpp"

// POST /poker/restores on the `admin` server - money a crashed game left behind → available.
// MaintenanceRestore: player_in_play(table) or player_in_waitlist(entry) → available.

BOXPP_HTTP(LedgerService, PokerRestore, body)
{
  const auto type    = body->kind() == ledger_api::HangingMoney::Table ? ledger::AccountType::PlayerInPlay : ledger::AccountType::PlayerInWaitlist;
  const auto hanging = ledger::chart::playerKey(type, body->player().value(), ledger_service::unitOf(*body->money_config()), body->ref().value());
  return ledger_service::answer(ledger_service::engine().post(ledger::templates::poker::maintenanceRestore(
    ledger_service::meta(ledger_api::UpdateBalanceReason::MaintenanceRestore), hanging, body->restore_run().value())));
}
