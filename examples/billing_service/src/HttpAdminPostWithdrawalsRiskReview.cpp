#include "generated/cpp/service/BillingService/endpoints/HttpAdminPostWithdrawalsRiskReview.hpp"

#include "billing/withdrawals/RiskReview.hpp"
#include "generated/cpp/enums/BillingFailureKind.hpp"
#include "src/glue/BillingLifetime.hpp"
#include "src/glue/FailureAnswer.hpp"

// POST /withdrawals/risk_review on `admin` (today's POST /private/withdrawal_risk_review): the Risk
// Manager's terminal decision; APPROVED pays out (the provider's answer).
// A failed payout is 502 with the provider's answer (today a 500 with it).

BOXPP_HTTP(BillingService, WithdrawalRiskReview body)
{
  const billing::Outcome<ProviderAnswer> paid = billing::withdrawals::reviewWithdrawal(billing_service::app(), *body);
  if (paid.ok())
  {
    return Result::ok(*paid.value);
  }
  if (paid.failure->kind() == billing_api::BillingFailureKind::ProviderFailed)
  {
    return Result::badGateway(paid.failure->description(), paid.failure->code());
  }
  return billing_service::answerFailure<Result>(*paid.failure);
}
