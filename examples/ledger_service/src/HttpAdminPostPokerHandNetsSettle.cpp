#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPokerHandNetsSettle.hpp"

#include "ledger/templates/poker.h"
#include "src/Ledger.hpp"

// POST /poker/hand_nets/settle on the `admin` server - a hand's result: losers' chips to the winners, the rake to the house and
// each player's participation rake, exactly, to their rake points.
// WinLoss, WinLossFinalization, ShowdownWinLoss, ShowdownWinLossFinalization: one entry per hand.

namespace
{
Receipt post(const PokerHandNetsSettled& body) noexcept
{
  return ledger_service::answer(ledger::templates::poker::handNetsSettled(ledger_service::meta(body.reason_id()), body));
}
} // namespace

BOXPP_HTTP(LedgerService, PokerHandNetsSettled, items)
{
  return ledger_service::each<Result>(items, post);
}
