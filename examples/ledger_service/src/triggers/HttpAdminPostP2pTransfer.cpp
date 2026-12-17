#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostP2pTransfer.hpp"

#include "service/LedgerService.hpp"

#include <boxpp/service/EachOf.hpp>

// POST /p2p/transfer on the `admin` server: player to player, one entry with one transfer. The
// sender's available balance must cover it (422 otherwise); the caller's idempotency key makes a
// retried request safe.

BOXPP_HTTP(LedgerService, LedgerService& service, P2pTransferred items)
{
  return Result::multiStatus(boxpp::eachOf(service, items, &LedgerService::p2pTransferred));
}
