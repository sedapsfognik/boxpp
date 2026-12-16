#include <chrono>
#include <cstdint>

#include <boxpp/service/chron/ChronSchedule.hpp>

namespace boxpp
{

ChronSchedule ChronSchedule::fromEndpoint(const std::uint64_t everyMs, const char* const cron, const bool runOnStart) noexcept
{
  if (cron != nullptr && *cron != '\0')
  {
    return ChronSchedule{
      .type       = Type::Cron,
      .cron       = cron,
      .runOnStart = runOnStart,
    };
  }

  return ChronSchedule{
    .type       = Type::Interval,
    .interval   = std::chrono::milliseconds(static_cast<std::int64_t>(everyMs)),
    .runOnStart = runOnStart,
  };
}

} // namespace boxpp
