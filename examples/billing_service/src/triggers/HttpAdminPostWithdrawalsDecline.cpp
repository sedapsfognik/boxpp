#include "generated/cpp/service/BillingService/endpoints/HttpAdminPostWithdrawalsDecline.hpp"

#include "service/BillingService.hpp"

// POST /withdrawals/decline on `admin` (today's POST /private/withdrawal_decline): PRM declines a
// withdrawal; the money is withheld.

BOXPP_HTTP(BillingService, BillingService& service, WithdrawalDecision body)
{
  return Result::of(service.declineWithdrawal(*body));
}
