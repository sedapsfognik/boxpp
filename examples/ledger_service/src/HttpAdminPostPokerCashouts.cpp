#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPokerCashouts.hpp"

#include "ledger/templates/poker.h"
#include "src/Ledger.hpp"

using boxpp::HttpResult;

// POST /poker/cashouts on the `admin` server - chips off a table: the table → available.
// Cashout and LogicErrorRestore: player_in_play(table) → available.

BOXPP_HTTP(LedgerService, PokerCashout, body)
{
  const auto meta = ledger_service::meta(body->reason());
  const auto unit = ledger_service::unitOf(*body->money_config());
  if (const auto& funds = body->funds())
  {
    if (const auto mixed = ledger_service::sameUnit(unit, funds))
    {
      return HttpResult<Receipt>(Pistache::Http::Code::Bad_Request, *mixed);
    }
    return ledger_service::answer(ledger_service::engine().post(ledger::templates::poker::cashoutAmount(
      meta, body->player().value(), body->table().value(), ledger_service::fundsOf(*funds), body->idempotency_key().value())));
  }
  return ledger_service::answer(ledger_service::engine().post(
    ledger::templates::poker::cashout(meta, body->player().value(), unit, body->table().value(), body->idempotency_key().value())));
}
