#include "generated/cpp/service/BillingService/endpoints/HttpAdminPostDepositsApprove.hpp"

#include "billing/deposits/DepositApprovals.hpp"
#include "src/glue/BillingLifetime.hpp"
#include "src/glue/FailureAnswer.hpp"

#include <optional>
#include <string>

// POST /deposits/approve on `admin` (today's POST /private/deposit_approve): PRM approves a held Payplace deposit.

BOXPP_HTTP(BillingService, DepositApproveByPrm body)
{
  const std::optional<BillingFailure> failed = billing::deposits::approveDepositByPrm(billing_service::app(), *body);
  return failed ? billing_service::answerFailure<Result>(*failed) : Result::ok();
}
