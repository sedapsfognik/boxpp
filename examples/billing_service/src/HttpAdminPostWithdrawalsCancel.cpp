#include "generated/cpp/service/BillingService/endpoints/HttpAdminPostWithdrawalsCancel.hpp"

#include "billing/withdrawals/CancelByPrm.hpp"
#include "src/glue/BillingLifetime.hpp"
#include "src/glue/FailureAnswer.hpp"

// POST /withdrawals/cancel on `admin` (today's POST /private/cancel_withdrawal): PRM cancels a
// withdrawal; the money returns.

BOXPP_HTTP(BillingService, WithdrawalDecision body)
{
  const std::optional<BillingFailure> failed = billing::withdrawals::cancelWithdrawalByPrm(billing_service::app(), *body);
  return failed ? billing_service::answerFailure<Result>(*failed) : Result::ok();
}
