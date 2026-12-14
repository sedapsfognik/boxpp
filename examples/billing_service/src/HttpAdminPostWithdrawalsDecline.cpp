#include "generated/cpp/service/BillingService/endpoints/HttpAdminPostWithdrawalsDecline.hpp"

#include "billing/withdrawals/DeclineWithdrawal.hpp"
#include "src/glue/BillingLifetime.hpp"
#include "src/glue/FailureAnswer.hpp"

// POST /withdrawals/decline on `admin` (today's POST /private/withdrawal_decline): PRM declines a
// withdrawal; the money is withheld.

BOXPP_HTTP(BillingService, WithdrawalDecision, body)
{
  const billing::Outcome<TerminalDecision> declined = billing::withdrawals::declineWithdrawal(billing_service::app(), *body);
  return declined.ok() ? Result::ok(*declined.value) : billing_service::answerFailure<Result>(*declined.failure);
}
