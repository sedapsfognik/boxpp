#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCasinoBets.hpp"

#include "ledger/templates/casino.h"
#include "src/Ledger.hpp"

// POST /casino/bets on the `admin` server - a casino stake: the player → the aggregator.
// CasinoBet and CasinoWageringBet: available (and a bonus's restricted money) → casino_aggregator_clearing.

BOXPP_HTTP(LedgerService, CasinoBet, body)
{
  const auto meta    = ledger_service::meta(body->reason());
  const bool partial = body->partial().value_or(false);
  if (const auto& bonus = body->bonus())
  {
    const ledger::templates::casino::wallet::StakeArgs stake{
      .owner =
        {
          .player  = body->player().value(),
          .unit    = ledger_service::unitOf(*body->stake()),
          .bonusId = bonus->value(),
        },
      .aggregator     = body->aggregator().value(),
      .roundId        = body->round().value(),
      .aggregatorTxId = body->tx().value(),
      .stake          = ledger_service::fundsOf(*body->stake()),
      .partial        = partial,
    };
    return ledger_service::answer(ledger::templates::casino::wallet::stake(meta, stake));
  }
  const ledger::templates::casino::BetArgs bet{
    .player         = body->player().value(),
    .aggregator     = body->aggregator().value(),
    .roundId        = body->round().value(),
    .aggregatorTxId = body->tx().value(),
    .stake          = ledger_service::fundsOf(*body->stake()),
    .partial        = partial,
  };
  return ledger_service::answer(ledger::templates::casino::bet(meta, bet));
}
