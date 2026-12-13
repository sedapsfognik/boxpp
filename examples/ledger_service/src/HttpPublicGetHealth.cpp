#include "generated/cpp/service/LedgerService/endpoints/HttpPublicGetHealth.hpp"

// GET /health on the `public` server: no authorization (the local environment's health check).

BOXPP_HTTP(LedgerService)
{
  return Result::ok(HealthResponseValidator::create()); // status is the spec's const: always "ok"
}
