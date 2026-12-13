#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCasinoBonusActivate.hpp"

#include "ledger/templates/casino/CasinoTemplates.hpp"
#include "src/Ledger.hpp"

// POST /casino/bonus/activate on the `admin` server - activate a casino bonus.
// CasinoBonusActivated: the principal, the allowance and the live markers.

namespace
{
Receipt post(const CasinoBonusActivated& body) noexcept
{
  return ledger_service::answer(ledger::templates::casino::bonusActivated(body));
}
} // namespace

BOXPP_HTTP(LedgerService, CasinoBonusActivated, items)
{
  return ledger_service::each<Result>(items, post);
}
