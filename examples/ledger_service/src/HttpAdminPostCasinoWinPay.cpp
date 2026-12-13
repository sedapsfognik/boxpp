#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCasinoWinPay.hpp"

#include "ledger/templates/casino.h"
#include "src/Ledger.hpp"

// POST /casino/win/pay on the `admin` server - a casino win or refund: the aggregator → the player.
// CasinoWin and CasinoRefund: casino_aggregator_clearing → available (or a bonus's held winnings).

namespace
{
Receipt post(const CasinoWinPaid& body) noexcept
{
  const ledger::templates::casino::WinArgs win{
    .player         = body.player_id().value(),
    .aggregator     = body.aggregator_id().value(),
    .roundId        = body.round_id().value(),
    .aggregatorTxId = body.aggregator_tx_id().value(),
    .funds          = ledger_service::fundsOf(*body.funds()),
    .bonusId        = ledger_service::textOf(body.bonus_id()),
  };
  return ledger_service::answer(ledger::templates::casino::winPaid(ledger_service::meta(body.reason()), win));
}
} // namespace

BOXPP_HTTP(LedgerService, CasinoWinPaid, items)
{
  return ledger_service::each<Result>(items, post);
}
