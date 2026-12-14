#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPokerBuyIn.hpp"

#include "ledger/operations/poker/PokerOperations.hpp"
#include "src/glue/Batch.hpp"
#include "src/glue/Receipts.hpp"

// POST /poker/buy_in on the `admin` server - PokerBoughtIn: chips onto a table, from available or (with an entry) from a waitlist entry.
// BuyIn, Rebuy, AutoRebuy: available or the entry → player_in_play(table); seating closes the entry.

namespace
{
Receipt postItem(const PokerBoughtIn& body) noexcept
{
  return ledger_service::receiptOfPosting(ledger::operations::poker::boughtIn(body));
}
} // namespace

BOXPP_HTTP(LedgerService, PokerBoughtIn, items)
{
  return Result::multiStatus(ledger_service::postEach(items, postItem));
}
