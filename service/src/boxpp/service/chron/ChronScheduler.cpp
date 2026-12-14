#include <algorithm>
#include <chrono>
#include <cstdint>
#include <ctime>
#include <string>
#include <utility>

#include <boxpp/service/chron/ChronScheduler.hpp>
#include <spdlog/spdlog.h>

namespace boxpp
{

ChronScheduler::ChronScheduler() noexcept = default;

ChronScheduler::~ChronScheduler() noexcept
{
  stop();
}

ChronScheduler::Job ChronScheduler::makeJob(std::string name, ChronSchedule schedule, JobFunction function) noexcept
{
  if (schedule.kind == ChronSchedule::Kind::Interval)
  {
    const bool valid = schedule.interval > std::chrono::milliseconds{0};
    if (!valid)
    {
      spdlog::error("[chron] job '{}' has non-positive interval, job disabled", name);
    }
    return Job{
      .name     = std::move(name),
      .schedule = std::move(schedule),
      .function = std::move(function),
      .valid    = valid,
    };
  }

  const detail::CronExpression cron = detail::CronExpression::parse(schedule.cron);
  if (cron.error)
  {
    spdlog::error("[chron] job '{}' has invalid cron '{}': {} — job disabled", name, schedule.cron, *cron.error);
  }
  return Job{
    .name     = std::move(name),
    .schedule = std::move(schedule),
    .function = std::move(function),
    .cron     = cron,
    .valid    = !cron.error,
  };
}

void ChronScheduler::addJob(std::string name, ChronSchedule schedule, JobFunction function) noexcept
{
  jobs_.push_back(makeJob(std::move(name), std::move(schedule), std::move(function)));
}

void ChronScheduler::start() noexcept
{
  if (running_.exchange(true))
  {
    return;
  }
  thread_ = std::thread(
    [this]()
    {
      run();
    });
  spdlog::info("[chron] scheduler started with {} job(s)", jobs_.size());
}

void ChronScheduler::stop() noexcept
{
  if (!running_.exchange(false))
  {
    return;
  }
  wakeUp_.notify_all();
  if (thread_.joinable())
  {
    thread_.join();
  }
  spdlog::info("[chron] scheduler stopped");
}

bool ChronScheduler::isRunning() const noexcept
{
  return running_.load();
}

std::uint64_t ChronScheduler::jobCount() const noexcept
{
  return jobs_.size();
}

void ChronScheduler::computeInitialRuns(const std::chrono::steady_clock::time_point now) noexcept
{
  for (Job& job : jobs_)
  {
    if (!job.valid)
    {
      continue;
    }
    job.nextRun = job.schedule.runOnStart ? now : computeNextRun(job, now);
  }
}

std::chrono::steady_clock::time_point ChronScheduler::computeNextRun(const Job& job, const std::chrono::steady_clock::time_point now) const noexcept
{
  if (job.schedule.kind == ChronSchedule::Kind::Interval)
  {
    const std::chrono::milliseconds interval = job.schedule.interval <= std::chrono::milliseconds{0} ? std::chrono::milliseconds{1000} : job.schedule.interval;
    return now + interval;
  }

  // Cron: find the next matching minute in UTC, then map that wall-clock delay
  // onto the steady clock so the worker can sleep precisely.
  const std::chrono::system_clock::time_point systemNow = std::chrono::system_clock::now();
  const std::time_t nowSeconds                          = std::chrono::system_clock::to_time_t(systemNow);
  std::time_t candidate                                 = nowSeconds - (nowSeconds % 60) + 60; // start at the next whole minute

  constexpr std::int32_t minutesInAYear = 366 * 24 * 60; // search up to a year ahead
  for (std::int32_t i = 0; i < minutesInAYear; ++i, candidate += 60)
  {
    std::tm time{};
    gmtime_r(&candidate, &time);
    if (!job.cron.matches(time))
    {
      continue;
    }
    const std::chrono::system_clock::time_point systemNext = std::chrono::system_clock::from_time_t(candidate);
    return now + std::chrono::duration_cast<std::chrono::steady_clock::duration>(systemNext - systemNow);
  }

  // No match within a year (shouldn't happen for valid expressions).
  return now + std::chrono::hours(24 * 366);
}

void ChronScheduler::executeJob(const std::string& name, const JobFunction& function) noexcept
{
  const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();

  spdlog::info("[chron] job '{}' started", name);

  const ChronResult result               = function();
  const std::int64_t elapsedMilliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
  if (result.isError())
  {
    spdlog::warn("[chron] job '{}' finished with error in {} ms: {}", name, elapsedMilliseconds, result.getError().value_or("unknown"));
  }
  else
  {
    spdlog::info("[chron] job '{}' finished in {} ms", name, elapsedMilliseconds);
  }
}

void ChronScheduler::run() noexcept
{
  std::unique_lock<std::mutex> lock(mutex_);
  computeInitialRuns(std::chrono::steady_clock::now());

  while (running_.load())
  {
    const std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();
    std::chrono::steady_clock::time_point next      = std::chrono::steady_clock::time_point::max();
    for (const Job& job : jobs_)
    {
      if (job.valid)
      {
        next = std::min(next, job.nextRun);
      }
    }

    if (next == std::chrono::steady_clock::time_point::max())
    {
      // No runnable jobs: sleep until stop().
      wakeUp_.wait(lock,
                   [this]()
                   {
                     return !running_.load();
                   });
      break;
    }

    if (next > now)
    {
      wakeUp_.wait_until(lock,
                         next,
                         [this]()
                         {
                           return !running_.load();
                         });
      continue; // re-evaluate (woken by deadline or stop())
    }

    // Run every job that is due, sequentially, without holding the lock.
    for (Job& job : jobs_)
    {
      if (!running_.load())
      {
        break;
      }
      if (!job.valid || job.nextRun > now)
      {
        continue;
      }

      job.nextRun                = computeNextRun(job, std::chrono::steady_clock::now());
      const std::string name     = job.name;
      const JobFunction function = job.function;

      lock.unlock();
      executeJob(name, function);
      lock.lock();
    }
  }
}

} // namespace boxpp
