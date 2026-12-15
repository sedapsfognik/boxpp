#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCasinoBonusActivate.hpp"

#include "LedgerService.hpp"

// POST /casino/bonus/activate on the `admin` server - activate a casino bonus.
// CasinoBonusActivated: the principal, the allowance and the live markers.

BOXPP_HTTP(LedgerService, LedgerService& service, CasinoBonusActivated items)
{
  return Result::multiStatus(service.postEach(items, &LedgerService::casinoBonusActivated));
}
