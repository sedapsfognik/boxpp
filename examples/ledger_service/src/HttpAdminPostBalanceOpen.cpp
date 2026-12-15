#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostBalanceOpen.hpp"

#include "LedgerService.hpp"

// POST /balance/open on the `admin` server - a balance that comes from outside the ledger's history.
// BalanceOpened (Initial, PresavedBalance): house_opening_balance → available.

BOXPP_HTTP(LedgerService, LedgerService& service, BalanceOpened items)
{
  return Result::multiStatus(service.postEach(items, &LedgerService::balanceOpened));
}
