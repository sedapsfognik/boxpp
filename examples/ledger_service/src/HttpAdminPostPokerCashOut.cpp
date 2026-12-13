#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPokerCashOut.hpp"

#include "ledger/templates/poker.h"
#include "src/Ledger.hpp"

// POST /poker/cash_out on the `admin` server - chips off a table: the table → available.
// Cashout and LogicErrorRestore: player_in_play(table) → available.

namespace
{
Receipt post(const PokerCashedOut& body) noexcept
{
  const auto meta = ledger_service::meta(body.reason());
  const auto unit = ledger_service::unitOf(*body.money_config());
  if (const auto& funds = body.funds())
  {
    if (const auto mixed = ledger_service::sameUnit(unit, funds))
    {
      return ledger_service::refused(ledger::PostingResult::Invalid, *mixed);
    }
    return ledger_service::answer(ledger_service::engine().post(ledger::templates::poker::cashedOut(
      meta, body.player_id().value(), body.table_id().value(), ledger_service::fundsOf(*funds), body.idempotency_key().value())));
  }
  return ledger_service::answer(ledger_service::engine().post(
    ledger::templates::poker::cashedOut(meta, body.player_id().value(), unit, body.table_id().value(), body.idempotency_key().value())));
}
} // namespace

BOXPP_HTTP(LedgerService, PokerCashedOut, items)
{
  return ledger_service::each<Result>(items, post);
}
