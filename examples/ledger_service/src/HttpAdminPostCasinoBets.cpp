#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCasinoBets.hpp"
#include "src/Ledger.hpp"

#include "ledger/templates/casino.h"

// POST /casino/bets on the `admin` server - a casino stake: the player → the aggregator.
// CasinoBet and CasinoWageringBet: available (and a bonus's restricted money) → casino_aggregator_clearing.

// clang-format off
BOXPP_HTTP(LedgerService, CasinoBet, body)
// clang-format on
{
  const auto meta    = ledger_service::meta(body->reason());
  const auto unit    = ledger_service::unitOf(body->currency());
  const bool partial = body->partial().value_or(false);
  if (const auto& bonus = body->bonus())
  {
    const ledger::templates::casino::wallet::StakeArgs stake{ .owner          = { .player = body->player().value(), .unit = unit, .bonusId = *bonus },
                                                              .aggregator     = body->aggregator().value(),
                                                              .roundId        = body->round().value(),
                                                              .aggregatorTxId = body->tx().value(),
                                                              .stake          = body->stake().value(),
                                                              .partial        = partial };
    return ledger_service::answer(ledger_service::engine().post(ledger::templates::casino::wallet::stake(meta, stake)));
  }
  const ledger::templates::casino::BetArgs bet{ .player         = body->player().value(),
                                                .unit           = unit,
                                                .aggregator     = body->aggregator().value(),
                                                .roundId        = body->round().value(),
                                                .aggregatorTxId = body->tx().value(),
                                                .stake          = body->stake().value(),
                                                .partial        = partial };
  return ledger_service::answer(ledger_service::engine().post(ledger::templates::casino::bet(meta, bet)));
}
