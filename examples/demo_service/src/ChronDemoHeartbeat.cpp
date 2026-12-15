#include "generated/cpp/service/DemoService/endpoints/ChronDemoHeartbeat.hpp"

#include "generated/cpp/service/DemoService/DemoService.hpp"
#include "storage/DemoStorage.hpp"

#include <string>

#include <spdlog/spdlog.h>

// Scheduled job. Declared in the spec as `chron/demo_heartbeat` with
// `every: 1m` and `runOnStart: true`. The scheduler invokes this on its own
// thread; `this` is the DemoService instance, so every declared resource is
// available by its typed accessor. The heartbeats are counted in the `cache`
// Redis, through the service's storage (DemoStorage), which turns a Redis
// error into a value. The wrapper automatically logs the job's start, end, and execution
// time — the body holds business logic only.
// Return ChronResult::ok() on success or ChronResult::error(...) to have the
// failure logged (the job stays scheduled either way).

BOXPP_CHRON(DemoService)
{
  demo::DemoStorage storage(*this);
  const boxpp::CreateResult<CounterData> count = storage.countHeartbeat();
  if (!count.model)
  {
    return boxpp::ChronResult::error(count.error.value_or("redis error"));
  }
  spdlog::info("[demo] heartbeat #{} — service '{}' is alive", count.model->value(), getServiceName());
  return boxpp::ChronResult::ok();
}
