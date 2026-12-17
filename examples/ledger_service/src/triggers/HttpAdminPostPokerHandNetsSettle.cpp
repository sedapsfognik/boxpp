#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPokerHandNetsSettle.hpp"

#include "service/LedgerService.hpp"

#include <boxpp/service/EachOf.hpp>

// POST /poker/hand_nets/settle on the `admin` server - a hand's result: losers' chips to the winners, the rake to the house and
// each player's participation rake, exactly, to their rake points.
// WinLoss, WinLossFinalization, ShowdownWinLoss, ShowdownWinLossFinalization: one entry per hand.

BOXPP_HTTP(LedgerService, LedgerService& service, PokerHandNetsSettled items)
{
  return Result::multiStatus(boxpp::eachOf(service, items, &LedgerService::pokerHandNetsSettled));
}
