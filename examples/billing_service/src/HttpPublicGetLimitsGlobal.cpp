#include "generated/cpp/service/BillingService/endpoints/HttpPublicGetLimitsGlobal.hpp"

#include "billing/catalog/GlobalLimitList.hpp"
#include "src/glue/BillingLifetime.hpp"
#include "src/glue/FailureAnswer.hpp"

// GET /limits/global on `public` (today's GET /public/limits/global_withdrawal_deposit_limits).

BOXPP_HTTP(BillingService)
{
  return Result::ok(billing::catalog::globalLimits(billing_service::app().settings()));
}
