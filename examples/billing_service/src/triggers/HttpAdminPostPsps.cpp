#include "generated/cpp/service/BillingService/endpoints/HttpAdminPostPsps.hpp"

#include "service/BillingService.hpp"

// POST /psps on `admin` (today's POST /private/psp).

BOXPP_HTTP(BillingService, BillingService& service, PspCreate body)
{
  return Result::of(service.addPsp(*body));
}
