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
// Schedules come in two flavours (ChronSchedule.hpp):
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
#include <boxpp/service/chron/ChronSchedule.hpp>
#include <boxpp/service/chron/detail/CronExpression.hpp>

#include <condition_variable>

namespace boxpp
{

class ChronScheduler
{
public:
  /// A job: what runs on each tick.
  using JobFunction = std::function<ChronResult()>;

  ChronScheduler() noexcept = default;
  ~ChronScheduler() noexcept;

  ChronScheduler(const ChronScheduler&)            = delete;
  ChronScheduler& operator=(const ChronScheduler&) = delete;

  /**
   * @brief Register a job. Must be called before start().
   *
   * A cron schedule that fails to parse is logged and the job is dropped
   * (the scheduler still runs the remaining jobs).
   */
  void addJob(std::string name, ChronSchedule schedule, JobFunction function) noexcept;

  /** @brief Launch the scheduler thread. No-op if already running. */
  void start() noexcept;

  /**
   * @brief Signal stop and join the scheduler thread. A job already executing
   *        runs to completion before the thread exits.
   */
  void stop() noexcept;

  bool isRunning() const noexcept;

  std::uint64_t jobCount() const noexcept;

private:
  struct Job
  {
    std::string name;
    ChronSchedule schedule;
    JobFunction function;

    detail::CronExpression cron{}; // the parsed schedule.cron (Type::Cron only)

    bool valid = true; // false: a malformed schedule, the job never runs
    std::chrono::steady_clock::time_point nextRun{};
  };

  /// The job, its schedule checked and its cron expression parsed (a problem logged and the job
  /// not valid).
  static Job makeJob(std::string name, ChronSchedule schedule, JobFunction function) noexcept;

  void run() noexcept;
  void computeInitialRuns(std::chrono::steady_clock::time_point now) noexcept;
  std::chrono::steady_clock::time_point computeNextRun(const Job& job, std::chrono::steady_clock::time_point now) const noexcept;
  void executeJob(const std::string& name, const JobFunction& function) noexcept;

  std::vector<Job> jobs_;
  std::atomic<bool> running_{false};
  std::thread thread_;
  std::mutex mutex_;
  std::condition_variable wakeUp_;
};

} // namespace boxpp
