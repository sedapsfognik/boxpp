#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCasinoBonusSettle.hpp"

#include "LedgerService.hpp"

// POST /casino/bonus/settle on the `admin` server - settle a casino bonus: completed or cancelled.
// CasinoBonusCompleted (completed) or CasinoBonusForfeiture (cancelled).

BOXPP_HTTP(LedgerService, LedgerService& service, CasinoBonusSettled items)
{
  return Result::multiStatus(service.postEach(items, &LedgerService::casinoBonusSettled));
}
