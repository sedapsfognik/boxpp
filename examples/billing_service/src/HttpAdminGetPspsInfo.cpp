#include "generated/cpp/service/BillingService/endpoints/HttpAdminGetPspsInfo.hpp"

#include "billing/catalog/PspAdmin.hpp"
#include "src/glue/BillingLifetime.hpp"
#include "src/glue/FailureAnswer.hpp"

// GET /psps/info on `admin` (today's POST /private/psps_info).

BOXPP_HTTP(BillingService)
{
  const billing::Outcome<PspsInfo> info = billing::catalog::pspsInfo(billing_service::app());
  return info.ok() ? Result::ok(*info.value) : billing_service::answerUnavailable<Result>(*info.failure);
}
