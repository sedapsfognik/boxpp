#include "generated/cpp/models/EchoResponse.hpp"
#include "generated/cpp/models/EchoResponseValidator.hpp"
#include "generated/cpp/service/DemoService/endpoints/HttpAdminPostEcho.hpp"

using boxpp::HttpResult;

// POST /echo on the `admin` HTTP server (port 9081), with a JSON body.
// Declared in the spec as `http/admin/post/echo` with `authorization: api_key`:
// the generated endpoint header injects the X-API-Key check (the admin
// server's key) before this body runs, and the body has already been
// validated as an EchoRequest (`body` parameter). Inside the macro body `this`
// is DemoService*, so every declared resource is available by its typed
// accessor: notesPostgres(), auditMysql(), cacheRedis(), busRmq(), ….

// clang-format off
BOXPP_HTTP(DemoService, EchoRequest, body)
// clang-format on
{
  return HttpResult<EchoResponse>(Pistache::Http::Code::Ok, EchoResponseValidator::create(body->text()).model);
}
