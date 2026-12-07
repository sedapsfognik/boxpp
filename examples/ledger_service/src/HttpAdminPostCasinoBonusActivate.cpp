#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCasinoBonusActivate.hpp"

#include "ledger/templates/casino.h"
#include "src/Ledger.hpp"

// POST /casino/bonus/activate on the `admin` server - activate a casino bonus.
// CasinoBonusActivated: the principal, the allowance and the live markers.

BOXPP_HTTP(LedgerService, CasinoBonusActivated, body)
{
  if (const auto err = ledger_service::sameUnit(ledger_service::unitOf(*body->money_config()), body->cashout_cap()))
  {
    return boxpp::HttpResult<Receipt>(Pistache::Http::Code::Bad_Request, *err);
  }
  const ledger::templates::casino::ActivateArgs activate{
    .owner =
      {
        .player  = body->player().value(),
        .unit    = ledger_service::unitOf(*body->money_config()),
        .bonusId = body->bonus().value(),
      },
    .depositUuid = ledger_service::textOf(body->deposit()),
    .cashoutCap  = ledger_service::fundsOf(body->cashout_cap()),
  };
  return ledger_service::answer(
    ledger::templates::casino::bonusActivated(ledger_service::meta(ledger_api::UpdateBalanceReason::CasinoBonusActivated), activate));
}
