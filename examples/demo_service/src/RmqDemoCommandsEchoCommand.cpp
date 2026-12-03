#include "generated/cpp/service/DemoService/endpoints/RmqDemoCommandsEchoCommand.hpp"

using boxpp::RmqResult;

// Queue demo_commands (connection `bus`), message EchoCommand — a DemoCommand
// with `type_id: const 1`. The queue is bound to demo.events / demo.commands.#
// (the spec, not the model, says so); a body {"type_id": 1, "text": "…"} is
// validated as an EchoCommand before this body runs. The Echoed event goes to
// demo.events / demo.events.echoed — and comes back on demo_events.

// clang-format off
BOXPP_RMQ(DemoService, EchoCommand, body)
// clang-format on
{
  return RmqResult<Echoed>(EchoedValidator::create(body->text()).model);
}
