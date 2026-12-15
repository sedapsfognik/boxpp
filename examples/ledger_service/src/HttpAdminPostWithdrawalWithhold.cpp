#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostWithdrawalWithhold.hpp"

#include "LedgerService.hpp"

// POST /withdrawal/withhold on the `admin` server: WithdrawalWithheld. PRM declined a withdrawal:
// pending → withheld, still the player's money, neither playable nor withdrawable (terminal).

BOXPP_HTTP(LedgerService, LedgerService& service, WithdrawalWithheld items)
{
  return Result::multiStatus(service.postEach(items, &LedgerService::withdrawalWithheld));
}
