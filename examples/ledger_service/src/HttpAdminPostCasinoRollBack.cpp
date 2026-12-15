#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostCasinoRollBack.hpp"

#include "LedgerService.hpp"

// POST /casino/roll_back on the `admin` server - roll back earlier callbacks of a round.
// CasinoRollback (and CasinoRefund of a named bet): the targets' money back the other way.

BOXPP_HTTP(LedgerService, LedgerService& service, CasinoRolledBack items)
{
  return Result::multiStatus(service.postEach(items, &LedgerService::casinoRolledBack));
}
