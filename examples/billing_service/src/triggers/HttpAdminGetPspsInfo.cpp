#include "generated/cpp/service/BillingService/endpoints/HttpAdminGetPspsInfo.hpp"

#include "service/BillingService.hpp"

// GET /psps/info on `admin` (today's POST /private/psps_info).

BOXPP_HTTP(BillingService, BillingService& service)
{
  return Result::of(service.getPspsInfo());
}
