#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPromotionsRakeback.hpp"
#include "src/Ledger.hpp"

#include "ledger/templates/poker.h"

// POST /promotions/rakeback on the `admin` server - rakeback: the house's rakeback expense → the player.
// Rakeback: house_rakeback_expense → available or player_in_play(table).

// clang-format off
BOXPP_HTTP(LedgerService, Rakeback, body)
// clang-format on
{
  return ledger_service::answer(ledger_service::engine().post(
    ledger::templates::poker::rakeback(ledger_service::meta(ledger_api::UpdateBalanceReason::Rakeback), body->player().value(), ledger_service::unitOf(body->currency(), body->money_type()),
      body->amount().value(), body->idempotency_key().value(), body->table())));
}
