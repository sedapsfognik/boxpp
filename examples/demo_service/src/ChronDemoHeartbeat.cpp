#include "generated/cpp/service/DemoService/endpoints/ChronDemoHeartbeat.hpp"

#include "generated/cpp/service/DemoService/DemoService.hpp"
#include "src/storage/CounterStorage.hpp"

#include <string>

#include <spdlog/spdlog.h>

// Scheduled job. Declared in the spec as `chron/demo_heartbeat` with
// `every: 1m` and `runOnStart: true`. The scheduler invokes this on its own
// thread; `this` is the DemoService instance, so every declared resource is
// available by its typed accessor — here the `cache` Redis, which counts the
// heartbeats (through the counter storage, which turns a Redis error into a
// value). The wrapper automatically logs the job's start, end, and execution
// time — the body holds business logic only.
// Return ChronResult::ok() on success or ChronResult::error(...) to have the
// failure logged (the job stays scheduled either way).

BOXPP_CHRON(DemoService)
{
  const demo::storage::Counted count = demo::storage::increment(*this, "demo:heartbeats");
  if (count.error)
  {
    return boxpp::ChronResult::error(*count.error);
  }
  spdlog::info("[demo] heartbeat #{} — service '{}' is alive", count.value, getServiceName());
  return boxpp::ChronResult::ok();
}
