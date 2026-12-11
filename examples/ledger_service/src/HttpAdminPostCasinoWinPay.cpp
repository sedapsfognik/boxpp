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
    .player         = body.player().value(),
    .aggregator     = body.aggregator().value(),
    .roundId        = body.round().value(),
    .aggregatorTxId = body.tx().value(),
    .funds          = ledger_service::fundsOf(*body.funds()),
    .bonusId        = ledger_service::textOf(body.bonus()),
  };
  return ledger_service::answer(ledger::templates::casino::winPaid(ledger_service::meta(body.reason()), win));
}
} // namespace

BOXPP_HTTP(LedgerService, CasinoWinPaid, items)
{
  return ledger_service::each<Result>(items, post);
}
