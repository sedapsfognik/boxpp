#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostManagedTopUp.hpp"

#include "LedgerService.hpp"

// POST /managed/top_up on the `admin` server - top up a house-managed player.
// ManagedPlayerTopUp: house_managed_float → available.

BOXPP_HTTP(LedgerService, LedgerService& service, ManagedToppedUp items)
{
  return Result::multiStatus(service.postEach(items, &LedgerService::managedToppedUp));
}
