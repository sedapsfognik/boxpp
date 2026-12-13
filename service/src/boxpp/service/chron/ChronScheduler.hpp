#pragma once

// ChronScheduler — lightweight in-process scheduler for periodic ("chron")
// jobs declared in a service spec via `chron/<job>` keys.
//
// Design guarantees (so handlers can be written without ceremony):
//   * Single worker thread → a job never overlaps itself, and handlers never
//     race each other for the service's shared resources (Redis, MySQL, ...).
//   * Error-safe → a job's ChronResult::error is logged; the scheduler keeps
//     running and the job stays scheduled. Jobs are noexcept (nothing throws).
//   * Shutdown-safe → stop() joins the worker; an in-flight job finishes first.
//
// Schedules come in two flavours:
//   * Interval ("every"): fixed std::chrono duration between runs.
//   * Cron: standard 5-field expression (min hour day-of-month month
//     day-of-week), evaluated in UTC at minute resolution.

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <boxpp/service/chron/ChronResult.hpp>

#include <condition_variable>

namespace boxpp
{

/**
 * @brief How often a chron job runs.
 */
struct ChronSchedule
{
  enum class Kind
  {
    Interval,
    Cron
  };

  Kind kind                          = Kind::Interval;
  std::chrono::milliseconds interval = std::chrono::milliseconds{0}; // Kind::Interval
  std::string cron                   = {};                           // Kind::Cron (5 fields, UTC)
  bool runOnStart                    = false;                        // fire once right after start()
};

/**
 * @brief Build a ChronSchedule from the values emitted by generated endpoint
 *        headers. Picks Cron when @p cron is a non-empty string, otherwise an
 *        Interval of @p everyMs milliseconds.
 */
inline ChronSchedule makeChronSchedule(std::uint64_t everyMs, const char* cron, bool runOnStart) noexcept
{
  if (cron != nullptr && *cron != '\0')
  {
    return ChronSchedule{
      .kind       = ChronSchedule::Kind::Cron,
      .cron       = cron,
      .runOnStart = runOnStart,
    };
  }
  return ChronSchedule{
    .kind       = ChronSchedule::Kind::Interval,
    .interval   = std::chrono::milliseconds(static_cast<std::int64_t>(everyMs)),
    .runOnStart = runOnStart,
  };
}

class ChronScheduler
{
public:
  using JobFn = std::function<ChronResult()>;

  ChronScheduler() = default;
  ~ChronScheduler() noexcept;

  ChronScheduler(const ChronScheduler&)            = delete;
  ChronScheduler& operator=(const ChronScheduler&) = delete;

  /**
   * @brief Register a job. Must be called before start().
   *
   * A cron schedule that fails to parse is logged and the job is dropped
   * (the scheduler still runs the remaining jobs).
   */
  void addJob(std::string name, ChronSchedule schedule, JobFn fn) noexcept;

  /** @brief Launch the scheduler thread. No-op if already running. */
  void start() noexcept;

  /**
   * @brief Signal stop and join the scheduler thread. A job already executing
   *        runs to completion before the thread exits.
   */
  void stop() noexcept;

  bool isRunning() const noexcept
  {
    return running_.load();
  }

  std::uint64_t jobCount() const noexcept
  {
    return jobs_.size();
  }

private:
  using SteadyTime = std::chrono::steady_clock::time_point;

  struct Job
  {
    std::string name;
    ChronSchedule schedule;
    JobFn fn;

    // Parsed cron field bitsets (bit i set ⇒ value i allowed). Cron only.
    std::uint64_t minutes     = 0; // 0..59
    std::uint64_t hours       = 0; // 0..23
    std::uint64_t daysOfMonth = 0; // 1..31
    std::uint64_t months      = 0; // 1..12
    std::uint64_t daysOfWeek  = 0; // 0..6 (Sun=0)
    bool domRestricted        = false;
    bool dowRestricted        = false;

    bool valid = true; // false ⇒ malformed cron, skip this job
    SteadyTime nextRun{};
  };

  void run() noexcept;
  void computeInitialRuns(SteadyTime now) noexcept;
  SteadyTime computeNextRun(const Job& job, SteadyTime now) const noexcept;
  void executeJob(const std::string& name, const JobFn& fn) noexcept;

  std::vector<Job> jobs_;
  std::atomic<bool> running_{false};
  std::thread thread_;
  std::mutex mutex_;
  std::condition_variable cv_;
};

} // namespace boxpp
