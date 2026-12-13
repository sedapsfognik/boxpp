#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCasinoBonusWinHold.hpp"

#include "ledger/templates/casino.h"
#include "src/Ledger.hpp"

// POST /casino/bonus/win/hold on the `admin` server - hold a poker or tournament win while a bonus is live.
// Holds: available → player_bonus_winnings(bonus).

namespace
{
Receipt post(const CasinoBonusWinHeld& body) noexcept
{
  const ledger::templates::casino::Owner owner{
    .player  = body.player_id().value(),
    .unit    = ledger_service::unitOf(*body.funds()),
    .bonusId = body.bonus_id().value(),
  };
  return ledger_service::answer(ledger::templates::casino::bonusWinHeld(
    ledger_service::meta(body.reason()), owner, ledger_service::fundsOf(*body.funds()), body.idempotency_key().value()));
}
} // namespace

BOXPP_HTTP(LedgerService, CasinoBonusWinHeld, items)
{
  return ledger_service::each<Result>(items, post);
}
