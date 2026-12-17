#include "generated/cpp/service/BillingService/endpoints/HttpAdminPostWithdrawalsApproveLegacy.hpp"

#include "service/BillingService.hpp"

// POST /withdrawals/approve/legacy on `admin` (today's POST /private/withdrawal_approve): the legacy
// approval; the provider's answer.
// A failed payout is 502 with the provider's answer (today a 500 with it).

BOXPP_HTTP(BillingService, BillingService& service, WithdrawalApprove body)
{
  return Result::of(service.approveWithdrawalLegacy(*body));
}
