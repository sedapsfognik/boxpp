#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCasinoWins.hpp"
#include "src/Ledger.hpp"

#include "ledger/templates/casino.h"

// POST /casino/wins on the `admin` server - a casino win or refund: the aggregator → the player.
// CasinoWin and CasinoRefund: casino_aggregator_clearing → available (or a bonus's held winnings).

// clang-format off
BOXPP_HTTP(LedgerService, CasinoWin, body)
// clang-format on
{
  const auto meta = ledger_service::meta(body->reason());
  const auto unit = ledger_service::unitOf(body->currency());
  if (const auto& bonus = body->bonus())
  {
    const ledger::templates::casino::wallet::WinArgs win{ .owner          = { .player = body->player().value(), .unit = unit, .bonusId = *bonus },
                                                          .aggregator     = body->aggregator().value(),
                                                          .roundId        = body->round().value(),
                                                          .aggregatorTxId = body->tx().value(),
                                                          .amount         = body->amount().value() };
    return ledger_service::answer(ledger_service::engine().post(ledger::templates::casino::wallet::win(meta, win)));
  }
  const ledger::templates::casino::WinArgs win{ .player         = body->player().value(),
                                                .unit           = unit,
                                                .aggregator     = body->aggregator().value(),
                                                .roundId        = body->round().value(),
                                                .aggregatorTxId = body->tx().value(),
                                                .realAmount     = body->amount().value() };
  return ledger_service::answer(ledger_service::engine().post(ledger::templates::casino::win(meta, win)));
}
