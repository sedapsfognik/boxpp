#include "generated/cpp/models/EchoResponse.hpp"
#include "generated/cpp/models/EchoResponseValidator.hpp"
#include "generated/cpp/models/requests/EchoRequest.hpp"
#include "generated/cpp/models/requests/EchoRequestValidator.hpp"
#include "generated/cpp/service/DemoService/endpoints/WsDemoEcho.hpp"

using boxpp::WsResult;

// WebSocket endpoint. Declared in the spec as `ws/demo.echo`; clients connect
// to /demo.echo and send an EchoRequest JSON message. The generated wrapper
// validates the payload before this body runs and serializes the returned
// EchoResponse back on the same connection.

// clang-format off
BOXPP_WS(DemoService, EchoRequest, body)
// clang-format on
{
  return WsResult<EchoResponse>(EchoResponseValidator::create(body->text()).model);
}
