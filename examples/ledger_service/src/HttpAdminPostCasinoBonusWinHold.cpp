#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCasinoBonusWinHold.hpp"

#include "ledger/templates/casino.h"
#include "src/Ledger.hpp"

// POST /casino/bonus/win/hold on the `admin` server - hold a poker or tournament win while a bonus is live.
// Holds: available → player_bonus_winnings(bonus).

BOXPP_HTTP(LedgerService, CasinoBonusWinHeld, body)
{
  const ledger::templates::casino::Owner owner{
    .player  = body->player().value(),
    .unit    = ledger_service::unitOf(*body->funds()),
    .bonusId = body->bonus().value(),
  };
  return ledger_service::answer(ledger::templates::casino::bonusWinHeld(
    ledger_service::meta(body->reason()), owner, ledger_service::fundsOf(*body->funds()), body->idempotency_key().value()));
}
