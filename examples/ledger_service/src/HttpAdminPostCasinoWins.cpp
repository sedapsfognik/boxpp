#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCasinoWins.hpp"

#include "ledger/templates/casino.h"
#include "src/Ledger.hpp"

// POST /casino/wins on the `admin` server - a casino win or refund: the aggregator → the player.
// CasinoWin and CasinoRefund: casino_aggregator_clearing → available (or a bonus's held winnings).

BOXPP_HTTP(LedgerService, CasinoWin, body)
{
  const auto meta = ledger_service::meta(body->reason());
  if (const auto& bonus = body->bonus())
  {
    const ledger::templates::casino::wallet::WinArgs win{
      .owner =
        {
          .player  = body->player().value(),
          .unit    = ledger_service::unitOf(*body->funds()),
          .bonusId = bonus->value(),
        },
      .aggregator     = body->aggregator().value(),
      .roundId        = body->round().value(),
      .aggregatorTxId = body->tx().value(),
      .funds          = ledger_service::fundsOf(*body->funds()),
    };
    return ledger_service::answer(ledger::templates::casino::wallet::win(meta, win));
  }
  const ledger::templates::casino::WinArgs win{
    .player         = body->player().value(),
    .aggregator     = body->aggregator().value(),
    .roundId        = body->round().value(),
    .aggregatorTxId = body->tx().value(),
    .realAmount     = ledger_service::fundsOf(*body->funds()),
  };
  return ledger_service::answer(ledger::templates::casino::win(meta, win));
}
