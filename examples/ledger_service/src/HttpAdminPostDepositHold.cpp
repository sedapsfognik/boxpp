#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostDepositHold.hpp"

#include "LedgerService.hpp"

// POST /deposit/hold on the `admin` server: DepositHeld. The deposit waits in the player's deposit
// hold for PRM review.

BOXPP_HTTP(LedgerService, LedgerService& service, DepositHeld items)
{
  return Result::multiStatus(service.postEach(items, &LedgerService::depositHeld));
}
