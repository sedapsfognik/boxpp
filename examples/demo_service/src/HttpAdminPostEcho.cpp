#include "generated/cpp/service/DemoService/endpoints/HttpAdminPostEcho.hpp"

#include "DemoService.hpp"

// POST /echo on the `admin` HTTP server (port 9081), with a JSON body.
// Declared in the spec as `http/admin/post/echo` with `authorization: api_key`:
// the generated endpoint header injects the X-API-Key check (the admin
// server's key) before this body runs, and the body has already been
// validated as an EchoRequest (`body` parameter).

BOXPP_HTTP(DemoService, DemoService& service, EchoRequest body)
{
  return Result::of(service.echo(body->text()));
}
