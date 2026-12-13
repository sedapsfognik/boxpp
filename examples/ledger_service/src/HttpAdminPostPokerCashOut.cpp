#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPokerCashOut.hpp"

#include "ledger/templates/poker.h"
#include "src/Ledger.hpp"

// POST /poker/cash_out on the `admin` server - chips off a table: the table → available.
// Cashout and LogicErrorRestore: player_in_play(table) → available.

namespace
{
Receipt post(const PokerCashedOut& body) noexcept
{
  return ledger_service::answer(ledger::templates::poker::cashedOut(ledger_service::meta(body.reason_id()), body));
}
} // namespace

BOXPP_HTTP(LedgerService, PokerCashedOut, items)
{
  return ledger_service::each<Result>(items, post);
}
