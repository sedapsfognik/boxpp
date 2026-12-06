#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCasinoBonusesSettle.hpp"

#include "ledger/templates/casino.h"
#include "src/Ledger.hpp"

// POST /casino/bonuses/settle on the `admin` server - settle a casino bonus: completed or cancelled.
// CasinoBonusCompleted (completed) or CasinoBonusForfeiture (cancelled).

BOXPP_HTTP(LedgerService, CasinoBonusSettle, body)
{
  const ledger::templates::casino::wallet::SettleArgs settle{
    .owner =
      {
        .player  = body->player().value(),
        .unit    = ledger_service::unitOf(*body->bonus_balance()),
        .bonusId = body->bonus().value(),
      },
    .campaign     = body->campaign().value(),
    .externalId   = body->external_id().value(),
    .bonusBalance = ledger_service::fundsOf(*body->bonus_balance()),
    .completed    = body->completed(),
    .cashoutCap   = ledger_service::fundsOf(body->cashout_cap()),
  };
  const auto reason = body->completed() ? ledger_api::UpdateBalanceReason::CasinoBonusCompleted : ledger_api::UpdateBalanceReason::CasinoBonusForfeiture;
  return ledger_service::answer(ledger::templates::casino::wallet::settle(ledger_service::meta(reason), settle));
}
