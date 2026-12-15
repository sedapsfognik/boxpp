#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostBalanceAdjust.hpp"

#include "LedgerService.hpp"

// POST /balance/adjust on the `admin` server: a manual correction by staff, against the house's
// house_manual_adjustment account. The model guarantees a signed, non-zero amount; the actor, the
// comment and the reason are stored on the entry for the audit.

BOXPP_HTTP(LedgerService, LedgerService& service, BalanceAdjusted items)
{
  return Result::multiStatus(service.postEach(items, &LedgerService::balanceAdjusted));
}
