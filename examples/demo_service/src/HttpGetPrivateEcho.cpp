#include "generated/cpp/models/EchoResponse.hpp"
#include "generated/cpp/models/EchoResponseValidator.hpp"
#include "generated/cpp/models/requests/EchoRequest.hpp"
#include "generated/cpp/service/DemoService/endpoints/GetPrivateEcho.hpp"

using boxpp::HttpResult;

// Authorized HTTP endpoint with a JSON body. Declared in the spec as
// `get/private/echo` with `authorization: api_key` — the generated endpoint
// header injects the X-API-Key check before this body runs, and the body has
// already been validated as an EchoRequest (`body` parameter).
//
// Inside the macro body `this` is DemoService*, so every configured subsystem
// is available: getRedis(), getMysql(), getRmq(), getTgBot(), getSettings().

// clang-format off
BOXPP_GET(DemoService, "/private/echo", EchoRequest, body)
// clang-format on
{
  return HttpResult<EchoResponse>(Pistache::Http::Code::Ok,
                                  EchoResponseValidator::create(body->text()).model);
}
