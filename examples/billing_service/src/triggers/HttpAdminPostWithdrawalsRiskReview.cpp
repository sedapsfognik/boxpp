#include "generated/cpp/service/BillingService/endpoints/HttpAdminPostWithdrawalsRiskReview.hpp"

#include "service/BillingService.hpp"

// POST /withdrawals/risk_review on `admin` (today's POST /private/withdrawal_risk_review): the Risk
// Manager's terminal decision; APPROVED pays out (the provider's answer).
// A failed payout is 502 with the provider's answer (today a 500 with it).

BOXPP_HTTP(BillingService, BillingService& service, WithdrawalRiskReview body)
{
  return Result::of(service.riskReview(*body));
}
