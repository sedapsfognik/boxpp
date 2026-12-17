#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCasinoBonusActivate.hpp"

#include "service/LedgerService.hpp"

#include <boxpp/service/EachOf.hpp>

// POST /casino/bonus/activate on the `admin` server - activate a casino bonus.
// CasinoBonusActivated: the principal, the allowance and the live markers.

BOXPP_HTTP(LedgerService, LedgerService& service, CasinoBonusActivated items)
{
  return Result::multiStatus(boxpp::eachOf(service, items, &LedgerService::casinoBonusActivated));
}
