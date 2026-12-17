#include "generated/cpp/service/DemoService/endpoints/ChronDemoHeartbeat.hpp"

#include "service/DemoService.hpp"

// Scheduled job. Declared in the spec as `chron/demo_heartbeat` with
// `every: 1m` and `runOnStart: true`. The scheduler invokes this on its own
// thread with the service; the heartbeat is counted in the `cache` Redis
// (DemoService::heartbeat, through the storage). The wrapper logs the job's
// start, end and execution time; a failure becomes ChronResult::error and is
// logged too (the job stays scheduled either way).

BOXPP_CHRON(DemoService, DemoService& service)
{
  return boxpp::ChronResult::of(service.heartbeat());
}
