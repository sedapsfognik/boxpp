#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostManagedFlush.hpp"

#include "service/LedgerService.hpp"

#include <boxpp/service/EachOf.hpp>

// POST /managed/flush on the `admin` server - take all of a house-managed player's money back.
// ManagedPlayerFlushBalance: all of available → house_managed_float.

BOXPP_HTTP(LedgerService, LedgerService& service, ManagedFlushed items)
{
  return Result::multiStatus(boxpp::eachOf(service, items, &LedgerService::managedFlushed));
}
