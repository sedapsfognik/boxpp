#include "generated/cpp/service/DemoService/endpoints/HttpPublicPostEchoBearer.hpp"

#include "service/DemoService.hpp"

// POST /echo/bearer on the `public` HTTP server. Declared in the spec with `auth: key(bearer)`: the
// caller sends the public server's `api_key` as `authorization: Bearer <key>` (RFC 6750), checked by the
// generated endpoint header before this body runs.

BOXPP_HTTP(DemoService, DemoService& service, EchoRequest body)
{
  return Result::of(service.echo(body->text()));
}
