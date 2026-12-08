#include "generated/cpp/service/DemoService/endpoints/HttpPublicGetHealth.hpp"

#include "generated/cpp/models/HealthResponse.hpp"
#include "generated/cpp/models/HealthResponseValidator.hpp"

// GET /health on the `public` HTTP server (port 9080), no authorization.
// Declared in the spec as `http/public/get/health`: the server, method and path
// come from the generated endpoint header, so the macro names only the
// service. The body answers through Result, the endpoint's generated type: one
// constructor per status the spec declares (here only 200: json::HealthResponse),
// so it can't answer anything else; serialization is handled around it.

BOXPP_HTTP(DemoService)
{
  return Result::ok(HealthResponseValidator::create(std::string{"OK"}));
}
