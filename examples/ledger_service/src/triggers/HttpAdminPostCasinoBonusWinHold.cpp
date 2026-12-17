#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCasinoBonusWinHold.hpp"

#include "service/LedgerService.hpp"

#include <boxpp/service/EachOf.hpp>

// POST /casino/bonus/win/hold on the `admin` server - hold a poker or tournament win while a bonus is live.
// Holds: available → player_bonus_winnings(bonus).

BOXPP_HTTP(LedgerService, LedgerService& service, CasinoBonusWinHeld items)
{
  return Result::multiStatus(boxpp::eachOf(service, items, &LedgerService::casinoBonusWinHeld));
}
