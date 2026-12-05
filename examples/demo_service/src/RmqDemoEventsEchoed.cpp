#include "generated/cpp/service/DemoService/endpoints/RmqDemoEventsEchoed.hpp"

#include <spdlog/spdlog.h>

// Queue demo_events (bound to demo.events / demo.events.#), message Echoed — a
// DemoEvent with `event: const echoed`. This family is told apart by a string;
// demo_commands' by an integer. No `response:`: the handler returns RmqAck.

// clang-format off
BOXPP_RMQ(DemoService, Echoed, body)
// clang-format on
{
  spdlog::info("[demo] echoed: '{}'", body->text());
  return boxpp::RmqAck::ok();
}
