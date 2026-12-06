#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPromotionsRakeback.hpp"

#include "ledger/templates/poker.h"
#include "src/Ledger.hpp"

// POST /promotions/rakeback on the `admin` server - rakeback: the house's rakeback expense → the player.
// Rakeback: house_rakeback_expense → available or player_in_play(table).

BOXPP_HTTP(LedgerService, Rakeback, body)
{
  return ledger_service::answer(
    ledger_service::engine().post(ledger::templates::poker::rakeback(ledger_service::meta(ledger_api::UpdateBalanceReason::Rakeback),
                                                                     body->player().value(),
                                                                     ledger_service::fundsOf(*body->funds()),
                                                                     body->idempotency_key().value(),
                                                                     ledger_service::textOf(body->table()))));
}
