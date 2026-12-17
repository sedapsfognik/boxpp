#include "generated/cpp/service/BillingService/endpoints/HttpAdminPostWithdrawalsCancel.hpp"

#include "service/BillingService.hpp"

// POST /withdrawals/cancel on `admin` (today's POST /private/cancel_withdrawal): PRM cancels a
// withdrawal; the money returns.

BOXPP_HTTP(BillingService, BillingService& service, WithdrawalDecision body)
{
  return Result::of(service.cancelWithdrawalByPrm(*body));
}
