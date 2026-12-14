#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostTournamentBuyIn.hpp"

#include "ledger/operations/other/OtherOperations.hpp"
#include "src/glue/Batch.hpp"
#include "src/glue/Receipts.hpp"

// POST /tournament/buy_in on the `admin` server - register, rebuy or add-on: buy-in → the pool, fee → the house, chips issued.
// BuyIn, Rebuy, AutoRebuy: the pool, the fee and the chips in one entry.

namespace
{
Receipt postItem(const TournamentBoughtIn& body) noexcept
{
  return ledger_service::receiptOfPosting(ledger::operations::tournament::boughtIn(body));
}
} // namespace

BOXPP_HTTP(LedgerService, TournamentBoughtIn, items)
{
  return Result::multiStatus(ledger_service::postEach(items, postItem));
}
