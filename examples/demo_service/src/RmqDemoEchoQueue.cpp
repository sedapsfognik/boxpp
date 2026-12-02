#include "generated/cpp/models/EchoResponse.hpp"
#include "generated/cpp/models/EchoResponseValidator.hpp"
#include "generated/cpp/models/requests/EchoRequest.hpp"
#include "generated/cpp/models/requests/EchoRequestValidator.hpp"
#include "generated/cpp/service/DemoService/endpoints/RmqDemoEchoQueueDemoEventsEchoRequest.hpp"

using boxpp::RmqResult;

// RabbitMQ endpoint. Declared in the spec as
// `rmq/demo_echo_queue@demo.events/demo.echo.request` — the base service
// declares the queue, binds it to the demo.events exchange on the
// demo.echo.request routing key, and consumes from it. The payload is
// validated as an EchoRequest before this body runs; messages that fail
// validation are nacked (not requeued). The returned EchoResponse is
// published to demo.events / demo.echo.response (from the spec).

// clang-format off
BOXPP_RMQ(DemoService, "demo_echo_queue@demo.events/demo.echo.request", EchoRequest, body)
// clang-format on
{
  return RmqResult<EchoResponse>(EchoResponseValidator::create(body->text()).model);
}
