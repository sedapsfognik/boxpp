#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPokerRakebackPay.hpp"

#include "ledger/operations/poker/PokerOperations.hpp"
#include "src/glue/Batch.hpp"
#include "src/glue/Receipts.hpp"

// POST /poker/rakeback/pay on the `admin` server - rakeback: the house's rakeback expense → the player.
// Rakeback: house_rakeback_expense → available or player_in_play(table).

namespace
{
Receipt postItem(const PokerRakebackPaid& body) noexcept
{
  return ledger_service::receiptOfPosting(ledger::operations::poker::rakebackPaid(body));
}
} // namespace

BOXPP_HTTP(LedgerService, PokerRakebackPaid, items)
{
  return Result::multiStatus(ledger_service::postEach(items, postItem));
}
