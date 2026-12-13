#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCasinoBonusSettle.hpp"

#include "ledger/templates/casino.h"
#include "src/Ledger.hpp"

// POST /casino/bonus/settle on the `admin` server - settle a casino bonus: completed or cancelled.
// CasinoBonusCompleted (completed) or CasinoBonusForfeiture (cancelled).

namespace
{
Receipt post(const CasinoBonusSettled& body) noexcept
{
  const auto reason = body.completed() ? ledger_api::UpdateBalanceReason::CasinoBonusCompleted : ledger_api::UpdateBalanceReason::CasinoBonusForfeiture;
  return ledger_service::answer(ledger::templates::casino::bonusSettled(ledger_service::meta(reason), body));
}
} // namespace

BOXPP_HTTP(LedgerService, CasinoBonusSettled, items)
{
  return ledger_service::each<Result>(items, post);
}
