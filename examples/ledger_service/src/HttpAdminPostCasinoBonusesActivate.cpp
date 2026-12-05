#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCasinoBonusesActivate.hpp"
#include "src/Ledger.hpp"

#include "ledger/templates/casino.h"

// POST /casino/bonuses/activate on the `admin` server - activate a casino bonus.
// CasinoBonusActivate: the principal, the allowance and the live markers.

// clang-format off
BOXPP_HTTP(LedgerService, CasinoBonusActivate, body)
// clang-format on
{
  const ledger::templates::casino::wallet::ActivateArgs activate{
    .owner       = { .player = body->player().value(), .unit = ledger_service::unitOf(body->currency()), .bonusId = body->bonus().value() },
    .depositUuid = body->deposit(),
    .cashoutCap  = body->cashout_cap().value() };
  return ledger_service::answer(ledger_service::engine().post(
    ledger::templates::casino::wallet::activate(ledger_service::meta(ledger_api::UpdateBalanceReason::CasinoBonusActivate), activate)));
}
