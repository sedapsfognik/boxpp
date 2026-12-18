#include "generated/cpp/service/BillingService/endpoints/HttpPublicGetLimitsGlobal.hpp"

#include "service/BillingService.hpp"

// GET /limits/global on `public` (today's GET /public/limits/global_withdrawal_deposit_limits).

BOXPP_HTTP(BillingService, BillingService& service)
{
  return Result::of(service.getGlobalLimits());
}
