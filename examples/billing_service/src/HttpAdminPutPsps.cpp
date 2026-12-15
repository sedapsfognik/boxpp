#include "generated/cpp/service/BillingService/endpoints/HttpAdminPutPsps.hpp"

#include "BillingService.hpp"

// PUT /psps on `admin` (today's PUT /private/psp).

BOXPP_HTTP(BillingService, BillingService& service, PspUpdate body)
{
  return Result::of(service.updatePsp(*body));
}
