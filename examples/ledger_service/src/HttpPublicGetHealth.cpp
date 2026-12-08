#include "generated/cpp/service/LedgerService/endpoints/HttpPublicGetHealth.hpp"

using boxpp::HttpResult;

// GET /health on the `public` server: no authorization (the local environment's health check).

BOXPP_HTTP(LedgerService)
{
  return HttpResult<HealthResponse>(HealthResponseValidator::create(std::string("ok")));
}
