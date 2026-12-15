#include "generated/cpp/service/LedgerService/endpoints/HttpPublicGetHealth.hpp"

#include "LedgerService.hpp"

// GET /health on the `public` server: no authorization (the local environment's health check).

BOXPP_HTTP(LedgerService, LedgerService& service)
{
  return Result::of(service.health());
}
