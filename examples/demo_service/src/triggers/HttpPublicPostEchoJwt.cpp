#include "generated/cpp/service/DemoService/endpoints/HttpPublicPostEchoJwt.hpp"

#include "service/DemoService.hpp"

// POST /echo/jwt on the `public` HTTP server. Declared in the spec with `auth: jwt(bearer)`: the caller
// sends a JWT as `authorization: Bearer <token>`; the generated endpoint header checks its HMAC-SHA512
// signature with the public server's `jwt_hs512key` (and its `exp`) before this body runs.

BOXPP_HTTP(DemoService, DemoService& service, EchoRequest body)
{
  return Result::of(service.echo(body->text()));
}
