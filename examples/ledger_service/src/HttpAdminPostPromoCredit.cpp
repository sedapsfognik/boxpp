#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPromoCredit.hpp"

#include "ledger/templates/other.h"
#include "src/Ledger.hpp"

// POST /promo/credit on the `admin` server - a promotional credit: the campaign's expense → the player.
// Every promotional credit: house_bonus_expense(campaign) → available or player_in_play(table).

namespace
{
Receipt post(const PromoCredited& body) noexcept
{
  return ledger_service::answer(ledger::templates::promo::credited(ledger_service::meta(body.reason_id()), body));
}
} // namespace

BOXPP_HTTP(LedgerService, PromoCredited, items)
{
  return ledger_service::each<Result>(items, post);
}
