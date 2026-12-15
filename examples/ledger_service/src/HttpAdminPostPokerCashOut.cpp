#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPokerCashOut.hpp"

#include "glue/Batch.hpp"
#include "glue/Receipts.hpp"
#include "ledger/operations/poker/PokerOperations.hpp"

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
