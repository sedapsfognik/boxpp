#include "generated/cpp/service/DemoService/DemoService.hpp"
#include "generated/cpp/service/DemoService/endpoints/ChronDemoHeartbeat.hpp"

#include <spdlog/spdlog.h>

#include <string>

// Scheduled job. Declared in the spec as `chron/demo_heartbeat` with
// `every: 1m` and `runOnStart: true`. The scheduler invokes this on its own
// thread; `this` is the DemoService instance, so every declared resource is
// available by its typed accessor — here the `cache` Redis (cacheRedis()),
// which counts the heartbeats. The wrapper automatically logs the job's start,
// end, and execution time — the body holds business logic only.
// Return ChronResult::ok() on success or ChronResult::error(...) to have the
// failure logged (the job stays scheduled either way).

// clang-format off
BOXPP_CHRON(DemoService)
// clang-format on
{
  try
  {
    const long long count = cacheRedis().getClient().incr("demo:heartbeats");
    spdlog::info("[demo] heartbeat #{} — service '{}' is alive", count, getServiceName());
  }
  catch (const sw::redis::Error& e)
  {
    return boxpp::ChronResult::error(std::string("redis 'cache' INCR demo:heartbeats failed: ") + e.what());
  }
  return boxpp::ChronResult::ok();
}
