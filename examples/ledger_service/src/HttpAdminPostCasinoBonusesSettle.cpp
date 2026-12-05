#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCasinoBonusesSettle.hpp"
#include "src/Ledger.hpp"

#include "ledger/templates/casino.h"

// POST /casino/bonuses/settle on the `admin` server - settle a casino bonus: completed or cancelled.
// CasinoBonusCompleted (completed) or CasinoBonusForfeiture (cancelled).

// clang-format off
BOXPP_HTTP(LedgerService, CasinoBonusSettle, body)
// clang-format on
{
  const ledger::templates::casino::wallet::SettleArgs settle{
    .owner        = { .player = body->player().value(), .unit = ledger_service::unitOf(body->currency()), .bonusId = body->bonus().value() },
    .campaign     = body->campaign().value(),
    .externalId   = body->external_id().value(),
    .bonusBalance = body->bonus_balance().value(),
    .completed    = body->completed(),
    .cashoutCap   = body->cashout_cap() };
  const auto reason = body->completed() ? ledger_api::UpdateBalanceReason::CasinoBonusCompleted : ledger_api::UpdateBalanceReason::CasinoBonusForfeiture;
  return ledger_service::answer(ledger_service::engine().post(ledger::templates::casino::wallet::settle(ledger_service::meta(reason), settle)));
}
