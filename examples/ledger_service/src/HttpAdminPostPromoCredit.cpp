#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostPromoCredit.hpp"

#include "LedgerService.hpp"

// POST /promo/credit on the `admin` server - a promotional credit: the campaign's expense → the player.
// Every promotional credit: house_bonus_expense(campaign) → available or player_in_play(table).

BOXPP_HTTP(LedgerService, LedgerService& service, PromoCredited items)
{
  return Result::multiStatus(service.postEach(items, &LedgerService::promoCredited));
}
