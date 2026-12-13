#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPokerCashOut.hpp"

#include "ledger/templates/poker/PokerTemplates.hpp"
#include "src/glue/Batch.hpp"
#include "src/glue/Receipts.hpp"

// POST /poker/cash_out on the `admin` server - chips off a table: the table → available.
// Cashout and LogicErrorRestore: player_in_play(table) → available.

namespace
{
Receipt post(const PokerCashedOut& body) noexcept
{
  return ledger_service::answer(ledger::templates::poker::cashedOut(body));
}
} // namespace

BOXPP_HTTP(LedgerService, PokerCashedOut, items)
{
  return Result::ok(ledger_service::each(items, post));
}
