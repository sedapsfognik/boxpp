#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPokerBuyIns.hpp"

#include "ledger/templates/poker.h"
#include "src/Ledger.hpp"

// POST /poker/buy_ins on the `admin` server - buy in or rebuy from available: available → the table.
// BuyIn, Rebuy, AutoRebuy: available → player_in_play(table).

BOXPP_HTTP(LedgerService, PokerBuyIn, body)
{
  return ledger_service::answer(ledger_service::engine().post(ledger::templates::poker::buyIn(ledger_service::meta(body->reason()),
                                                                                              body->player().value(),
                                                                                              body->table().value(),
                                                                                              ledger_service::fundsOf(*body->funds()),
                                                                                              body->idempotency_key().value())));
}
