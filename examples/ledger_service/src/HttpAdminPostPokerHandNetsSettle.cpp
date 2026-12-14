#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPokerHandNetsSettle.hpp"

#include "ledger/templates/poker/PokerTemplates.hpp"
#include "src/glue/Batch.hpp"
#include "src/glue/Receipts.hpp"

// POST /poker/hand_nets/settle on the `admin` server - a hand's result: losers' chips to the winners, the rake to the house and
// each player's participation rake, exactly, to their rake points.
// WinLoss, WinLossFinalization, ShowdownWinLoss, ShowdownWinLossFinalization: one entry per hand.

namespace
{
Receipt postItem(const PokerHandNetsSettled& body) noexcept
{
  return ledger_service::receiptOfPosting(ledger::templates::poker::handNetsSettled(body));
}
} // namespace

BOXPP_HTTP(LedgerService, PokerHandNetsSettled, items)
{
  return Result::multiStatus(ledger_service::postEach(items, postItem));
}
