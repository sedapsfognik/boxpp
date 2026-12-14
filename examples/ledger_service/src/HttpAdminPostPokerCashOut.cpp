#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPokerCashOut.hpp"

#include "ledger/operations/poker/PokerOperations.hpp"
#include "src/glue/Batch.hpp"
#include "src/glue/Receipts.hpp"

// POST /poker/cash_out on the `admin` server - chips off a table: the table → available.
// Cashout and LogicErrorRestore: player_in_play(table) → available.

namespace
{
Receipt postItem(const PokerCashedOut& body) noexcept
{
  return ledger_service::receiptOfPosting(ledger::operations::poker::cashedOut(body));
}
} // namespace

BOXPP_HTTP(LedgerService, PokerCashedOut, items)
{
  return Result::multiStatus(ledger_service::postEach(items, postItem));
}
