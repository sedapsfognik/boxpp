#include "generated/cpp/service/LedgerService/endpoints/HttpAdminPostWithdrawalReturn.hpp"

#include "LedgerService.hpp"

// POST /withdrawal/return on the `admin` server: WithdrawalReturned. Cancelled or declined: pending →
// available. The body says why (WithdrawalCancelByPlayer, WithdrawalWebhookDeclineByPp, ...).

BOXPP_HTTP(LedgerService, LedgerService& service, WithdrawalReturned items)
{
  return Result::multiStatus(service.postEach(items, &LedgerService::withdrawalReturned));
}
