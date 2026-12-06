#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCasinoBonusesActivate.hpp"

#include "ledger/templates/casino.h"
#include "src/Ledger.hpp"

// POST /casino/bonuses/activate on the `admin` server - activate a casino bonus.
// CasinoBonusActivate: the principal, the allowance and the live markers.

BOXPP_HTTP(LedgerService, CasinoBonusActivate, body)
{
  const ledger::templates::casino::wallet::ActivateArgs activate{
    .owner =
      {
        .player  = body->player().value(),
        .unit    = ledger_service::unitOf(*body->cashout_cap()),
        .bonusId = body->bonus().value(),
      },
    .depositUuid = body->deposit(),
    .cashoutCap  = ledger_service::fundsOf(*body->cashout_cap()),
  };
  return ledger_service::answer(
    ledger::templates::casino::wallet::activate(ledger_service::meta(ledger_api::UpdateBalanceReason::CasinoBonusActivate), activate));
}
