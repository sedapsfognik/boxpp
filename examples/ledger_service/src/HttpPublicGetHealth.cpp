#include "generated/cpp/service/LedgerService/endpoints/HttpPublicGetHealth.hpp"

using boxpp::HttpResult;

// GET /health on the `public` server: no authorization (the local environment's health check).

// clang-format off
BOXPP_HTTP(LedgerService)
// clang-format on
{
  return HttpResult<HealthResponse>(HealthResponseValidator::create(std::string("ok")));
}
