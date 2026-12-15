#include "generated/cpp/service/BillingService/endpoints/HttpAdminPostWithdrawalsApprove.hpp"

#include "billing/withdrawals/ApproveWithdrawal.hpp"
#include "generated/cpp/enums/BillingFailureKind.hpp"
#include "src/glue/BillingLifetime.hpp"
#include "src/glue/FailureAnswer.hpp"

// POST /withdrawals/approve on `admin` (today's POST /private/v2/withdrawal_approve): PRM approves a
// withdrawal and billing pays it out; the provider's answer.
// A failed payout is 502 with the provider's answer (today a 500 with it).

BOXPP_HTTP(BillingService, WithdrawalApprove body)
{
  const billing::Outcome<ProviderAnswer> paid = billing::withdrawals::approveWithdrawal(billing_service::app(), *body);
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
