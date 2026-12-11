#include <algorithm>
#include <cctype>
#include <cstdint>
#include <ctime>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <boxpp/service/ChronScheduler.hpp>
#include <spdlog/spdlog.h>

namespace boxpp
{

namespace
{

// Trim ASCII whitespace from both ends.
std::string trim(const std::string& s)
{
  std::uint64_t b = 0;
  std::uint64_t e = s.size();
  while (b < e && std::isspace(static_cast<unsigned char>(s[b])))
  {
    ++b;
  }
  while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1])))
  {
    --e;
  }
  return s.substr(b, e - b);
}

std::vector<std::string> split(const std::string& s, char sep)
{
  std::vector<std::string> out;
  std::string cur;
  for (const char c : s)
  {
    if (c == sep)
    {
      out.push_back(cur);
      cur.clear();
    }
    else
    {
      cur.push_back(c);
    }
  }
  out.push_back(cur);
  return out;
}

std::int32_t toInt(const std::string& s)
{
  std::size_t idx      = 0; // std::stoi reports the parsed length as a std::size_t
  const std::int32_t v = std::stoi(s, &idx);
  if (idx != s.size())
  {
    throw std::invalid_argument("trailing characters in number: '" + s + "'");
  }
  return v;
}

// Parse one cron field into a bitset over [lo, hi]. Supports:
//   *           any value
//   */n         every n-th value across the whole range
//   a           single value
//   a-b         inclusive range
//   a-b/n       inclusive range, every n-th
//   a/n         a..hi, every n-th
//   x,y,z       comma-separated list of any of the above
// For day-of-week, value 7 is folded to 0 (both mean Sunday).
// `restricted` is set true when the field is not a bare "*".
std::uint64_t parseCronField(const std::string& rawField, std::int32_t lo, std::int32_t hi, bool isDow, bool& restricted)
{
  const std::string field = trim(rawField);
  if (field.empty())
  {
    throw std::invalid_argument("empty cron field");
  }

  restricted = (field != "*");

  std::uint64_t bits = 0;
  const auto setVal  = [&](std::int32_t v)
  {
    if (isDow && v == 7)
    {
      v = 0;
    }
    if (v < lo || v > hi)
    {
      throw std::invalid_argument("cron value " + std::to_string(v) + " out of range [" + std::to_string(lo) + "," + std::to_string(hi) + "]");
    }
    bits |= (std::uint64_t{1} << v);
  };

  for (const std::string& tokenRaw : split(field, ','))
  {
    const std::string token = trim(tokenRaw);
    if (token.empty())
    {
      throw std::invalid_argument("empty cron list element");
    }

    const auto slash        = token.find('/');
    const bool hasStep      = slash != std::string::npos;
    const std::string base  = hasStep ? trim(token.substr(0, slash)) : token;
    const std::int32_t step = hasStep ? toInt(trim(token.substr(slash + 1))) : 1;
    if (step <= 0)
    {
      throw std::invalid_argument("cron step must be positive");
    }

    const auto [first, last] = [&]() -> std::pair<std::int32_t, std::int32_t>
    {
      if (base == "*")
      {
        return {lo, hi};
      }
      if (const auto dash = base.find('-'); dash != std::string::npos)
      {
        return {toInt(trim(base.substr(0, dash))), toInt(trim(base.substr(dash + 1)))};
      }
      const std::int32_t value = toInt(base);
      // A bare value with a step (a/n) runs from a to the top of the range.
      return {value, hasStep ? hi : value};
    }();

    const std::int32_t a = (isDow && first == 7) ? 0 : first;
    const std::int32_t b = (isDow && last == 7) ? 0 : last;
    if (a > b)
    {
      throw std::invalid_argument("cron range start greater than end");
    }

    for (std::int32_t v = a; v <= b; v += step)
    {
      setVal(v);
    }
  }

  return bits;
}

} // namespace

ChronScheduler::~ChronScheduler()
{
  stop();
}

void ChronScheduler::addJob(std::string name, ChronSchedule schedule, JobFn fn)
{
  Job job{
    .name     = std::move(name),
    .schedule = std::move(schedule),
    .fn       = std::move(fn),
  };

  if (job.schedule.kind == ChronSchedule::Kind::Cron)
  {
    const std::vector<std::string> fields = split(trim(job.schedule.cron), ' ');
    // split on single spaces may yield empty tokens for runs of spaces; drop them
    std::vector<std::string> parts;
    for (const auto& f : fields)
    {
      if (!trim(f).empty())
      {
        parts.push_back(trim(f));
      }
    }

    if (parts.size() != 5)
    {
      spdlog::error("[chron] job '{}' has invalid cron '{}' (expected 5 fields), job disabled", job.name, job.schedule.cron);
      job.valid = false;
    }
    else
    {
      try
      {
        bool dummyRestricted = false;
        job.minutes          = parseCronField(parts[0], 0, 59, false, dummyRestricted);
        job.hours            = parseCronField(parts[1], 0, 23, false, dummyRestricted);
        job.daysOfMonth      = parseCronField(parts[2], 1, 31, false, job.domRestricted);
        job.months           = parseCronField(parts[3], 1, 12, false, dummyRestricted);
        job.daysOfWeek       = parseCronField(parts[4], 0, 6, true, job.dowRestricted);
      }
      catch (const std::exception& e)
      {
        spdlog::error("[chron] job '{}' has invalid cron '{}': {} — job disabled", job.name, job.schedule.cron, e.what());
        job.valid = false;
      }
    }
  }
  else if (job.schedule.interval <= std::chrono::milliseconds{0})
  {
    spdlog::error("[chron] job '{}' has non-positive interval, job disabled", job.name);
    job.valid = false;
  }

  jobs_.push_back(std::move(job));
}

void ChronScheduler::start()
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

void ChronScheduler::stop()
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

void ChronScheduler::computeInitialRuns(const SteadyTime now)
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

ChronScheduler::SteadyTime ChronScheduler::computeNextRun(const Job& job, const SteadyTime now) const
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

void ChronScheduler::executeJob(const std::string& name, const JobFn& fn)
{
  using Clock          = std::chrono::steady_clock;
  const auto startTime = Clock::now();
  const auto elapsedMs = [&startTime]()
  {
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - startTime).count();
  };

  spdlog::info("[chron] job '{}' started", name);

  try
  {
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
  catch (const std::exception& e)
  {
    spdlog::error("[chron] job '{}' threw after {} ms: {}", name, elapsedMs(), e.what());
  }
  catch (...)
  {
    spdlog::error("[chron] job '{}' threw unknown exception after {} ms", name, elapsedMs());
  }
}

void ChronScheduler::run()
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
