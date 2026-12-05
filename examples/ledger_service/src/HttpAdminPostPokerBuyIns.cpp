#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPokerBuyIns.hpp"
#include "src/Ledger.hpp"

#include "ledger/templates/poker.h"

// POST /poker/buy_ins on the `admin` server - buy in or rebuy from available: available → the table.
// BuyIn, Rebuy, AutoRebuy: available → player_in_play(table).

// clang-format off
BOXPP_HTTP(LedgerService, PokerBuyIn, body)
// clang-format on
{
  return ledger_service::answer(ledger_service::engine().post(
    ledger::templates::poker::buyIn(ledger_service::meta(body->reason()),
      body->player().value(), ledger_service::unitOf(body->currency(), body->money_type()), body->table().value(), body->amount().value(), body->idempotency_key().value())));
}
