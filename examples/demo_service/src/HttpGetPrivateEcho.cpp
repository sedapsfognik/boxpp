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
// It is served on the `admin` HTTP server (`server: admin` in the spec), whose
// settings entry holds the API key. Inside the macro body `this` is
// DemoService*, so every declared resource is available by its typed accessor:
// notesPostgres(), auditMysql(), cacheRedis(), busRmq(), mainTgBot(), ….

// clang-format off
BOXPP_GET(DemoService, "/private/echo", EchoRequest, body)
// clang-format on
{
  return HttpResult<EchoResponse>(Pistache::Http::Code::Ok,
                                  EchoResponseValidator::create(body->text()).model);
}
