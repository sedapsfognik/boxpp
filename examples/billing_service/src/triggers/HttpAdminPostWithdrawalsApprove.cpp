#include "generated/cpp/service/BillingService/endpoints/HttpAdminPostWithdrawalsApprove.hpp"

#include "service/BillingService.hpp"

// POST /withdrawals/approve on `admin` (today's POST /private/v2/withdrawal_approve): PRM approves a
// withdrawal and billing pays it out; the provider's answer.
// A failed payout is 502 with the provider's answer (today a 500 with it).

BOXPP_HTTP(BillingService, BillingService& service, WithdrawalApprove body)
{
  return Result::of(service.approveWithdrawal(*body));
}
