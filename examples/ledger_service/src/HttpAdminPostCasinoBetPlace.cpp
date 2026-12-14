#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCasinoBetPlace.hpp"

#include "ledger/operations/casino/CasinoOperations.hpp"
#include "src/glue/Batch.hpp"
#include "src/glue/Receipts.hpp"

// POST /casino/bet/place on the `admin` server - a casino stake: the player → the aggregator.
// CasinoBetPlaced (CasinoBet, CasinoWageringBet): available, or with a live bonus its deposit, then available, then held winnings → casino_aggregator_clearing.

namespace
{
Receipt postItem(const CasinoBetPlaced& body) noexcept
{
  return ledger_service::receiptOfPosting(ledger::operations::casino::betPlaced(body));
}
} // namespace

BOXPP_HTTP(LedgerService, CasinoBetPlaced, items)
{
  return Result::multiStatus(ledger_service::postEach(items, postItem));
}
