#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPokerHandNetsSettle.hpp"

#include "ledger/templates/poker.h"
#include "src/Ledger.hpp"

#include <vector>

// POST /poker/hand_nets/settle on the `admin` server - a hand's result: losers' chips to the winners, the rake to the house and
// each player's participation rake, exactly, to their rake points.
// WinLoss, WinLossFinalization, ShowdownWinLoss, ShowdownWinLossFinalization: one entry per hand.

namespace
{
Receipt post(const PokerHandNetsSettled& body) noexcept
{
  std::vector<ledger::templates::poker::NetResult> players;
  for (const auto& p : body.players())
  {
    players.push_back({
      .player        = p.player_id().value(),
      .net           = ledger_service::fundsOf(*p.net()),
      .participation = p.participation().value(),
      .leftTable     = p.left_table(),
    });
  }
  const ledger::templates::poker::NetSettlementArgs hand{
    .tableId = body.table_id().value(),
    .handId  = body.hand_id().value(),
    .rake    = ledger_service::fundsOf(*body.rake()),
    .players = std::move(players),
  };
  return ledger_service::answer(ledger::templates::poker::handNetsSettled(ledger_service::meta(body.reason()), hand));
}
} // namespace

BOXPP_HTTP(LedgerService, PokerHandNetsSettled, items)
{
  return ledger_service::each<Result>(items, post);
}
