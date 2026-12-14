#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCasinoWinPay.hpp"

#include "ledger/operations/casino/CasinoOperations.hpp"
#include "src/glue/Batch.hpp"
#include "src/glue/Receipts.hpp"

// POST /casino/win/pay on the `admin` server - a casino win or refund: the aggregator → the player.
// CasinoWin and CasinoRefund: casino_aggregator_clearing → available (or a bonus's held winnings).

namespace
{
Receipt postItem(const CasinoWinPaid& body) noexcept
{
  return ledger_service::receiptOfPosting(ledger::operations::casino::winPaid(body));
}
} // namespace

BOXPP_HTTP(LedgerService, CasinoWinPaid, items)
{
  return Result::multiStatus(ledger_service::postEach(items, postItem));
}
