#include "generated/cpp/service/DemoService/endpoints/HttpPublicGetHealth.hpp"

#include "generated/cpp/models/HealthResponse.hpp"
#include "generated/cpp/models/HealthResponseValidator.hpp"

using boxpp::HttpResult;

// GET /health on the `public` HTTP server (port 9080), no authorization.
// Declared in the spec as `http/public/get/health`: the server, method and path
// come from the generated endpoint header, so the macro names only the
// service. The body returns an HttpResult wrapping a validated response
// model; serialization and the status code are handled around it.

BOXPP_HTTP(DemoService)
{
  return HttpResult<HealthResponse>(HealthResponseValidator::create(std::string{"OK"}));
}
