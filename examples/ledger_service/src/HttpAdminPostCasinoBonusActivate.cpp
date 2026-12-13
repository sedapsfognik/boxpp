#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCasinoBonusActivate.hpp"

#include "ledger/templates/casino.h"
#include "src/Ledger.hpp"

// POST /casino/bonus/activate on the `admin` server - activate a casino bonus.
// CasinoBonusActivated: the principal, the allowance and the live markers.

namespace
{
Receipt post(const CasinoBonusActivated& body) noexcept
{
  if (const auto err = ledger_service::sameUnit(ledger_service::unitOf(*body.money_config()), body.cashout_cap()))
  {
    return ledger_service::refused(ledger::PostingResult::Invalid, *err);
  }
  const ledger::templates::casino::ActivateArgs activate{
    .owner =
      {
        .player  = body.player_id().value(),
        .unit    = ledger_service::unitOf(*body.money_config()),
        .bonusId = body.bonus_id().value(),
      },
    .depositUuid = ledger_service::textOf(body.deposit_id()),
    .cashoutCap  = ledger_service::fundsOf(body.cashout_cap()),
  };
  return ledger_service::answer(
    ledger::templates::casino::bonusActivated(ledger_service::meta(ledger_api::UpdateBalanceReason::CasinoBonusActivated), activate));
}
} // namespace

BOXPP_HTTP(LedgerService, CasinoBonusActivated, items)
{
  return ledger_service::each<Result>(items, post);
}
