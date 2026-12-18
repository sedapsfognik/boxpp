#include "generated/cpp/service/BillingService/endpoints/HttpPublicGetHealth.hpp"

#include "service/BillingService.hpp"

// GET /health on the `public` server: the service answers.

BOXPP_HTTP(BillingService, BillingService& service)
{
  return Result::of(service.getHealth());
}
