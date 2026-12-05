#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCasinoBonusesHold.hpp"
#include "src/Ledger.hpp"

#include "ledger/templates/casino.h"

// POST /casino/bonuses/hold on the `admin` server - hold a poker or tournament win while a bonus is live.
// Holds: available → player_bonus_winnings(bonus).

// clang-format off
BOXPP_HTTP(LedgerService, CasinoBonusHold, body)
// clang-format on
{
  return ledger_service::answer(ledger_service::engine().post(
    ledger::templates::casino::wallet::hold(ledger_service::meta(body->reason()),
      { .player = body->player().value(), .unit = ledger_service::unitOf(body->currency()), .bonusId = body->bonus().value() }, body->amount().value(), body->idempotency_key().value())));
}
