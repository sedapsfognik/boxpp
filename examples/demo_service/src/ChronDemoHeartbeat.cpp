#include "generated/cpp/service/DemoService/endpoints/ChronDemoHeartbeat.hpp"

#include "generated/cpp/service/DemoService/DemoService.hpp"

#include <cstdint>
#include <string>

#include <boxpp/service/RedisClient.hpp>
#include <spdlog/spdlog.h>

// Scheduled job. Declared in the spec as `chron/demo_heartbeat` with
// `every: 1m` and `runOnStart: true`. The scheduler invokes this on its own
// thread; `this` is the DemoService instance, so every declared resource is
// available by its typed accessor — here the `cache` Redis (cacheRedis()),
// which counts the heartbeats. The wrapper automatically logs the job's start,
// end, and execution time — the body holds business logic only.
// Return ChronResult::ok() on success or ChronResult::error(...) to have the
// failure logged; a thrown Redis error is reported the same way by BOXPP_CHRON
// (the job stays scheduled either way).

BOXPP_CHRON(DemoService)
{
  const std::int64_t count = cacheRedis().getClient().incr("demo:heartbeats");
  spdlog::info("[demo] heartbeat #{} — service '{}' is alive", count, getServiceName());
  return boxpp::ChronResult::ok();
}
