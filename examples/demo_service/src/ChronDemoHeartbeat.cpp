#include "generated/cpp/service/DemoService/DemoService.hpp"
#include "generated/cpp/service/DemoService/endpoints/ChronDemoHeartbeat.hpp"

#include <spdlog/spdlog.h>

// Scheduled job. Declared in the spec as `chron/demo_heartbeat` with
// `every: 1m` and `runOnStart: true`. The scheduler invokes this on its own
// thread; `this` is the DemoService instance, so getRedis()/getMysql()/
// getSettings() are all available. The wrapper automatically logs the job's
// start, end, and execution time — the body holds business logic only.
// Return ChronResult::ok() on success or ChronResult::error(...) to have the
// failure logged (the job stays scheduled either way).

// clang-format off
BOXPP_CHRON(DemoService)
// clang-format on
{
  spdlog::info("[demo] heartbeat — service '{}' is alive", getServiceName());
  return boxpp::ChronResult::ok();
}
