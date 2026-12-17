#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCasinoBonusSettle.hpp"

#include "service/LedgerService.hpp"

#include <boxpp/service/EachOf.hpp>

// POST /casino/bonus/settle on the `admin` server - settle a casino bonus: completed or cancelled.
// CasinoBonusCompleted (completed) or CasinoBonusForfeiture (cancelled).

BOXPP_HTTP(LedgerService, LedgerService& service, CasinoBonusSettled items)
{
  return Result::multiStatus(boxpp::eachOf(service, items, &LedgerService::casinoBonusSettled));
}
