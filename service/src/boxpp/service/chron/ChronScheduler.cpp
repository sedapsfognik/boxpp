#include <algorithm>
#include <cctype>
#include <cstdint>
#include <ctime>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/adapters/detail/NumberText.hpp>
#include <boxpp/service/chron/ChronScheduler.hpp>
#include <spdlog/spdlog.h>

#include <string_view>

namespace boxpp
{

namespace
{

// Trim ASCII whitespace from both ends.
std::string_view trim(const std::string_view s) noexcept
{
  std::uint64_t b = 0;
  std::uint64_t e = s.size();
  while (b < e && std::isspace(static_cast<unsigned char>(charAt(s, b))))
  {
    ++b;
  }
  while (e > b && std::isspace(static_cast<unsigned char>(charAt(s, e - 1))))
  {
    --e;
  }
  return slice(s, b, e - b);
}

// The parts of `s` between `sep`s, each trimmed (empty parts kept).
std::vector<std::string_view> split(const std::string_view s, const char sep) noexcept
{
  std::vector<std::string_view> out;
  std::uint64_t start = 0;
  while (true)
  {
    const std::uint64_t end = std::min<std::uint64_t>(s.find(sep, start), s.size()); // npos -> end
    out.push_back(trim(slice(s, start, end - start)));
    if (end >= s.size())
    {
      return out;
    }
    start = end + 1;
  }
}

// A cron field parsed into a bitset over [lo, hi], or the reason it isn't one.
struct CronField
{
  std::uint64_t bits = 0;
  bool restricted    = false; // not a bare "*"
  std::optional<std::string> error;
};

// Parse one cron field into a bitset over [lo, hi]. Supports:
//   *           any value
//   */n         every n-th value across the whole range
//   a           single value
//   a-b         inclusive range
//   a-b/n       inclusive range, every n-th
//   a/n         a..hi, every n-th
//   x,y,z       comma-separated list of any of the above
// For day-of-week, value 7 is folded to 0 (both mean Sunday).
CronField parseCronField(const std::string_view rawField, const std::int32_t lo, const std::int32_t hi, const bool isDow) noexcept
{
  const std::string_view field = trim(rawField);
  if (field.empty())
  {
    return CronField{0, false, "empty cron field"};
  }

  CronField out{0, field != "*", std::nullopt};
  const auto fail = [&out](std::string error) noexcept
  {
    out.error = std::move(error);
    return out;
  };
  const auto number = [](const std::string_view text) noexcept
  {
    return detail::numberFromText<std::int32_t>(trim(text));
  };

  for (const std::string_view token : split(field, ','))
  {
    if (token.empty())
    {
      return fail("empty cron list element");
    }

    const auto slash                       = token.find('/');
    const bool hasStep                     = slash != std::string_view::npos;
    const std::string_view base            = hasStep ? trim(slice(token, 0, slash)) : token;
    const std::optional<std::int32_t> step = hasStep ? number(slice(token, slash + 1)) : std::optional<std::int32_t>(1);
    if (!step || *step <= 0)
    {
      return fail("cron step must be a positive number in '" + std::string(token) + "'");
    }

    const auto dash = base.find('-');
    const std::optional<std::int32_t> first =
      base == "*" ? std::optional<std::int32_t>(lo) : number(dash == std::string_view::npos ? base : slice(base, 0, dash));
    // A bare value with a step (a/n) runs from a to the top of the range.
    const std::optional<std::int32_t> last = base == "*" || (dash == std::string_view::npos && hasStep) ? std::optional<std::int32_t>(hi)
                                             : dash == std::string_view::npos                           ? first
                                                                                                        : number(slice(base, dash + 1));
    if (!first || !last)
    {
      return fail("'" + std::string(token) + "' is not a number, a range or *");
    }

    const std::int32_t a = (isDow && *first == 7) ? 0 : *first;
    const std::int32_t b = (isDow && *last == 7) ? 0 : *last;
    if (a < lo || b > hi)
    {
      return fail("cron value out of range [" + std::to_string(lo) + "," + std::to_string(hi) + "] in '" + std::string(token) + "'");
    }
    if (a > b)
    {
      return fail("cron range start greater than end in '" + std::string(token) + "'");
    }
    for (std::int32_t v = a; v <= b; v += *step)
    {
      out.bits |= (std::uint64_t{1} << v);
    }
  }
  return out;
}

} // namespace

ChronScheduler::~ChronScheduler() noexcept
{
  stop();
}

void ChronScheduler::addJob(std::string name, ChronSchedule schedule, JobFn fn) noexcept
{
  Job job{
    .name     = std::move(name),
    .schedule = std::move(schedule),
    .fn       = std::move(fn),
  };

  if (job.schedule.kind == ChronSchedule::Kind::Cron)
  {
    // Five fields separated by runs of spaces.
    std::vector<std::string_view> parts;
    for (const std::string_view f : split(job.schedule.cron, ' '))
    {
      if (!f.empty())
      {
        parts.push_back(f);
      }
    }

    if (parts.size() != 5)
    {
      spdlog::error("[chron] job '{}' has invalid cron '{}' (expected 5 fields), job disabled", job.name, job.schedule.cron);
      job.valid = false;
    }
    else
    {
      auto part                              = parts.begin();
      const CronField minute                 = parseCronField(*part++, 0, 59, false);
      const CronField hour                   = parseCronField(*part++, 0, 23, false);
      const CronField dom                    = parseCronField(*part++, 1, 31, false);
      const CronField month                  = parseCronField(*part++, 1, 12, false);
      const CronField dow                    = parseCronField(*part, 0, 6, true);
      const std::optional<std::string> error = minute.error  ? minute.error
                                               : hour.error  ? hour.error
                                               : dom.error   ? dom.error
                                               : month.error ? month.error
                                                             : dow.error;
      if (error)
      {
        spdlog::error("[chron] job '{}' has invalid cron '{}': {} — job disabled", job.name, job.schedule.cron, *error);
        job.valid = false;
      }
      job.minutes       = minute.bits;
      job.hours         = hour.bits;
      job.daysOfMonth   = dom.bits;
      job.months        = month.bits;
      job.daysOfWeek    = dow.bits;
      job.domRestricted = dom.restricted;
      job.dowRestricted = dow.restricted;
    }
  }
  else if (job.schedule.interval <= std::chrono::milliseconds{0})
  {
    spdlog::error("[chron] job '{}' has non-positive interval, job disabled", job.name);
    job.valid = false;
  }

  jobs_.push_back(std::move(job));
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
  cv_.notify_all();
  if (thread_.joinable())
  {
    thread_.join();
  }
  spdlog::info("[chron] scheduler stopped");
}

void ChronScheduler::computeInitialRuns(const SteadyTime now) noexcept
{
  for (auto& job : jobs_)
  {
    if (!job.valid)
    {
      continue;
    }
    job.nextRun = job.schedule.runOnStart ? now : computeNextRun(job, now);
  }
}

ChronScheduler::SteadyTime ChronScheduler::computeNextRun(const Job& job, const SteadyTime now) const noexcept
{
  if (job.schedule.kind == ChronSchedule::Kind::Interval)
  {
    const auto interval = job.schedule.interval <= std::chrono::milliseconds{0} ? std::chrono::milliseconds{1000} : job.schedule.interval;
    return now + interval;
  }

  // Cron: find the next matching minute in UTC, then map that wall-clock delay
  // onto the steady clock so the worker can sleep precisely.
  using namespace std::chrono;
  const auto sysNow          = system_clock::now();
  const std::time_t nowTimeT = system_clock::to_time_t(sysNow);
  std::time_t t              = nowTimeT - (nowTimeT % 60) + 60; // start at the next whole minute

  constexpr std::int32_t kMaxMinutes = 366 * 24 * 60; // search up to a year ahead
  for (std::int32_t i = 0; i < kMaxMinutes; ++i, t += 60)
  {
    std::tm tmv{};
    gmtime_r(&t, &tmv);

    const std::int32_t minute = tmv.tm_min;
    const std::int32_t hour   = tmv.tm_hour;
    const std::int32_t dom    = tmv.tm_mday;
    const std::int32_t mon    = tmv.tm_mon + 1;
    const std::int32_t dow    = tmv.tm_wday; // 0=Sun

    if (!(job.minutes & (std::uint64_t{1} << minute)))
    {
      continue;
    }
    if (!(job.hours & (std::uint64_t{1} << hour)))
    {
      continue;
    }
    if (!(job.months & (std::uint64_t{1} << mon)))
    {
      continue;
    }

    const bool domMatch = (job.daysOfMonth & (std::uint64_t{1} << dom)) != 0;
    const bool dowMatch = (job.daysOfWeek & (std::uint64_t{1} << dow)) != 0;
    const bool dayOk    = (job.domRestricted && job.dowRestricted) ? (domMatch || dowMatch) // standard cron OR semantics
                          : job.domRestricted                      ? domMatch
                          : job.dowRestricted                      ? dowMatch
                                                                   : true;
    if (!dayOk)
    {
      continue;
    }

    const auto sysNext = system_clock::from_time_t(t);
    return now + duration_cast<steady_clock::duration>(sysNext - sysNow);
  }

  // No match within a year (shouldn't happen for valid expressions).
  return now + hours(24 * 366);
}

void ChronScheduler::executeJob(const std::string& name, const JobFn& fn) noexcept
{
  using Clock          = std::chrono::steady_clock;
  const auto startTime = Clock::now();
  const auto elapsedMs = [&startTime]()
  {
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - startTime).count();
  };

  spdlog::info("[chron] job '{}' started", name);

  const ChronResult result = fn();
  if (result.isError())
  {
    spdlog::warn("[chron] job '{}' finished with error in {} ms: {}", name, elapsedMs(), result.getError().value_or("unknown"));
  }
  else
  {
    spdlog::info("[chron] job '{}' finished in {} ms", name, elapsedMs());
  }
}

void ChronScheduler::run() noexcept
{
  std::unique_lock<std::mutex> lock(mutex_);
  computeInitialRuns(std::chrono::steady_clock::now());

  while (running_.load())
  {
    const auto now = std::chrono::steady_clock::now();
    auto next      = SteadyTime::max();
    for (const auto& job : jobs_)
    {
      if (job.valid)
      {
        next = std::min(next, job.nextRun);
      }
    }

    if (next == SteadyTime::max())
    {
      // No runnable jobs — sleep until stop().
      cv_.wait(lock,
               [this]()
               {
                 return !running_.load();
               });
      break;
    }

    if (next > now)
    {
      cv_.wait_until(lock,
                     next,
                     [this]()
                     {
                       return !running_.load();
                     });
      continue; // re-evaluate (woken by deadline or stop())
    }

    // Run every job that is due, sequentially, without holding the lock.
    for (auto& job : jobs_)
    {
      if (!running_.load())
      {
        break;
      }
      if (!job.valid || job.nextRun > now)
      {
        continue;
      }

      job.nextRun            = computeNextRun(job, std::chrono::steady_clock::now());
      const std::string name = job.name;
      const JobFn fn         = job.fn;

      lock.unlock();
      executeJob(name, fn);
      lock.lock();
    }
  }
}

} // namespace boxpp
