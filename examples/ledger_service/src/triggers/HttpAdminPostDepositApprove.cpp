#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostDepositApprove.hpp"

#include "service/LedgerService.hpp"

#include <boxpp/service/EachOf.hpp>

// POST /deposit/approve on the `admin` server: DepositApproved. The provider approved a deposit; the
// money comes from the provider's clearing account to the player, repaying any debt first. The
// transaction plus state are the idempotency key, so a repeated webhook (or the same RabbitMQ event)
// is AlreadyPosted.

BOXPP_HTTP(LedgerService, LedgerService& service, DepositApproved items)
{
  return Result::multiStatus(boxpp::eachOf(service, items, &LedgerService::depositApproved));
}
