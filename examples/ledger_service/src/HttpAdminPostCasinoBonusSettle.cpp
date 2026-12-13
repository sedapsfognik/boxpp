#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCasinoBonusSettle.hpp"

#include "ledger/templates/casino/CasinoTemplates.hpp"
#include "src/Ledger.hpp"

// POST /casino/bonus/settle on the `admin` server - settle a casino bonus: completed or cancelled.
// CasinoBonusCompleted (completed) or CasinoBonusForfeiture (cancelled).

namespace
{
Receipt post(const CasinoBonusSettled& body) noexcept
{
  return ledger_service::answer(ledger::templates::casino::bonusSettled(body));
}
} // namespace

BOXPP_HTTP(LedgerService, CasinoBonusSettled, items)
{
  return ledger_service::each<Result>(items, post);
}
