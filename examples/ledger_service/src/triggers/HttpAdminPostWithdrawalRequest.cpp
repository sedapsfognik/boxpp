#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostWithdrawalRequest.hpp"

#include "service/LedgerService.hpp"

#include <boxpp/service/EachOf.hpp>

// POST /withdrawal/request on the `admin` server: WithdrawalRequested. Available → pending withdrawal.
// Each step of a withdrawal is its own entry, keyed by the transaction and the step.

BOXPP_HTTP(LedgerService, LedgerService& service, WithdrawalRequested items)
{
  return Result::multiStatus(boxpp::eachOf(service, items, &LedgerService::withdrawalRequested));
}
