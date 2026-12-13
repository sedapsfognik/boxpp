#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCasinoBonusSettle.hpp"

#include "ledger/templates/casino.h"
#include "src/Ledger.hpp"

// POST /casino/bonus/settle on the `admin` server - settle a casino bonus: completed or cancelled.
// CasinoBonusCompleted (completed) or CasinoBonusForfeiture (cancelled).

namespace
{
Receipt post(const CasinoBonusSettled& body) noexcept
{
  const ledger::templates::casino::SettleArgs settle{
    .owner =
      {
        .player  = body.player_id().value(),
        .unit    = ledger_service::unitOf(*body.bonus_balance()),
        .bonusId = body.bonus_id().value(),
      },
    .campaign     = body.campaign_id().value(),
    .externalId   = body.settlement_id().value(),
    .bonusBalance = ledger_service::fundsOf(*body.bonus_balance()),
    .completed    = body.completed(),
    .cashoutCap   = ledger_service::fundsOf(body.cashout_cap()),
  };
  const auto reason = body.completed() ? ledger_api::UpdateBalanceReason::CasinoBonusCompleted : ledger_api::UpdateBalanceReason::CasinoBonusForfeiture;
  return ledger_service::answer(ledger::templates::casino::bonusSettled(ledger_service::meta(reason), settle));
}
} // namespace

BOXPP_HTTP(LedgerService, CasinoBonusSettled, items)
{
  return ledger_service::each<Result>(items, post);
}
