#include "generated/cpp/service/DemoService/endpoints/HttpPublicGetHealth.hpp"

#include "service/DemoService.hpp"

// GET /health on the `public` HTTP server (port 9080), public (no `auth:`).
// Declared in the spec as `http/public/get/health`: the server, method and path
// come from the generated endpoint header. The body answers through Result, the
// endpoint's generated type: one constructor per status the spec declares (here
// only 200: json::HealthResponse), and Result::of(outcome), which answers a
// value with it and a failure with the status its kind maps to (or boxpp's 500).

BOXPP_HTTP(DemoService, DemoService& service)
{
  return Result::of(service.getHealth());
}
