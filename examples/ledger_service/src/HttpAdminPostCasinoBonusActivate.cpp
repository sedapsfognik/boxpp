#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCasinoBonusActivate.hpp"

#include "ledger/templates/casino.h"
#include "src/Ledger.hpp"

// POST /casino/bonus/activate on the `admin` server - activate a casino bonus.
// CasinoBonusActivated: the principal, the allowance and the live markers.

namespace
{
Receipt post(const CasinoBonusActivated& body) noexcept
{
  const auto unit = ledger_service::unitOf(body.money_config()); // absent: the template refuses it
  if (const auto err = unit ? ledger_service::sameUnit(*unit, body.cashout_cap()) : std::nullopt)
  {
    return ledger_service::refused(ledger::PostingResult::Invalid, *err);
  }
  return ledger_service::answer(ledger::templates::casino::bonusActivated(ledger_service::meta(ledger_api::UpdateBalanceReason::CasinoBonusActivated), body));
}
} // namespace

BOXPP_HTTP(LedgerService, CasinoBonusActivated, items)
{
  return ledger_service::each<Result>(items, post);
}
