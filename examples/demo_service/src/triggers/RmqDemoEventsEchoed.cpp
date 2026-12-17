#include "generated/cpp/service/DemoService/endpoints/RmqDemoEventsEchoed.hpp"

#include "service/DemoService.hpp"

// Queue demo_events (bound to demo.events / demo.events.#), message Echoed — a
// DemoEvent with `event: const echoed`. This family is told apart by a string;
// demo_commands' by an integer. No `response:`: Result is boxpp::RmqAck.

BOXPP_RMQ(DemoService, DemoService& service, Echoed body)
{
  return Result::of(service.echoed(*body));
}
