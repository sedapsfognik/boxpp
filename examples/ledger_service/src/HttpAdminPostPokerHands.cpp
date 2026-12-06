#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPokerHands.hpp"

#include "ledger/templates/poker.h"
#include "src/Ledger.hpp"

#include <vector>

// POST /poker/hands on the `admin` server - a hand's result: losers' chips to the winners, the rake to the house and
// each player's participation rake, exactly, to their rake points.
// WinLoss, WinLossFinalization, ShowdownWinLoss, ShowdownWinLossFinalization: one entry per hand.

BOXPP_HTTP(LedgerService, PokerHand, body)
{
  std::vector<ledger::templates::poker::NetResult> players;
  for (const auto& p : body->players())
  {
    players.push_back({
      .player        = p.player().value(),
      .net           = ledger_service::fundsOf(*p.net()),
      .participation = p.participation().value(),
      .leftTable     = p.left_table(),
    });
  }
  const ledger::templates::poker::NetSettlementArgs hand{
    .tableId = body->table().value(),
    .handId  = body->hand().value(),
    .rake    = ledger_service::fundsOf(*body->rake()),
    .players = std::move(players),
  };
  return ledger_service::answer(ledger::templates::poker::settleHandFromNets(ledger_service::meta(body->reason()), hand));
}
