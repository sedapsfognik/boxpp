#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPokerHands.hpp"
#include "src/Ledger.hpp"

#include "ledger/templates/poker.h"

#include <vector>

// POST /poker/hands on the `admin` server - a hand's result: losers' chips to the winners, the rake to the house and
// each player's participation rake, exactly, to their rake points.
// WinLoss, WinLossFinalization, ShowdownWinLoss, ShowdownWinLossFinalization: one entry per hand.

// clang-format off
BOXPP_HTTP(LedgerService, PokerHand, body)
// clang-format on
{
  std::vector<ledger::templates::poker::NetResult> players;
  for (const auto& p : body->players())
    players.push_back({ .player = p.player().value(), .net = p.net().value(), .participation = p.participation().value(), .leftTable = p.left_table() });
  const ledger::templates::poker::NetSettlementArgs hand{ .tableId = body->table().value(),
                                                         .handId  = body->hand().value(),
                                                         .unit    = ledger_service::unitOf(body->currency(), body->money_type()),
                                                         .rake    = body->rake().value(),
                                                         .players = std::move(players) };
  return ledger_service::answer(ledger::templates::poker::settleHandFromNets(ledger_service::meta(body->reason()), hand));
}
