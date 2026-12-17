#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostManagedTopUp.hpp"

#include "service/LedgerService.hpp"

#include <boxpp/service/EachOf.hpp>

// POST /managed/top_up on the `admin` server - top up a house-managed player.
// ManagedPlayerTopUp: house_managed_float → available.

BOXPP_HTTP(LedgerService, LedgerService& service, ManagedToppedUp items)
{
  return Result::multiStatus(boxpp::eachOf(service, items, &LedgerService::managedToppedUp));
}
