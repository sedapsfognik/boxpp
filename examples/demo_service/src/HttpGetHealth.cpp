#include "generated/cpp/models/HealthResponse.hpp"
#include "generated/cpp/models/HealthResponseValidator.hpp"
#include "generated/cpp/service/DemoService/endpoints/GetPublicHealth.hpp"

using boxpp::HttpResult;

// Public HTTP endpoint (no authorization). Declared in the spec as
// `get/public/health`. The macro body returns an HttpResult wrapping a
// validated response model; serialization and status code handling are
// done by the generated route wrapper.

// clang-format off
BOXPP_GET(DemoService, "/public/health")
// clang-format on
{
  return HttpResult<HealthResponse>(HealthResponseValidator::create(std::string{ "OK" }));
}
