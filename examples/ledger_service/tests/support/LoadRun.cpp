#include "support/LoadRun.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>

namespace ledger::test
{

namespace
{

// What a group's threads add up while the run lasts.
struct GroupTotals
{
  std::atomic<std::uint64_t> calls{0};
  std::atomic<std::uint64_t> posted{0};
  std::atomic<std::uint64_t> failed{0};
  std::mutex mutex;
  std::vector<std::uint64_t> micros;
  std::string firstFailure;
};

double percentileMs(const std::vector<std::uint64_t>& sortedMicros, const std::uint64_t percent) noexcept
{
  const std::uint64_t size = sortedMicros.size();
  if (size == 0)
  {
    return 0;
  }

  const std::uint64_t index = std::min<std::uint64_t>(size - 1, size * percent / 100);
  return static_cast<double>(sortedMicros.at(index)) / 1000.0;
}

void callUntilStopped(const Load& load, GroupTotals& totals, const std::atomic<bool>& stop, const std::uint32_t thread) noexcept
{
  std::vector<std::uint64_t> mine;
  mine.reserve(65536);
  for (std::uint64_t n = 0; !stop.load(std::memory_order_relaxed); ++n)
  {
    const std::chrono::steady_clock::time_point before = std::chrono::steady_clock::now();
    const LoadStep step                                = load.call(thread, n);
    const std::chrono::microseconds took               = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - before);
    mine.push_back(static_cast<std::uint64_t>(std::max<std::int64_t>(0, took.count())));
    ++totals.calls;
    totals.posted += step.posted;
    if (step.failed > 0 && totals.failed.fetch_add(step.failed) == 0)
    {
      const std::lock_guard<std::mutex> lock(totals.mutex);
      totals.firstFailure = step.failure;
    }
  }

  const std::lock_guard<std::mutex> lock(totals.mutex);
  totals.micros.insert(totals.micros.end(), mine.begin(), mine.end());
}

} // namespace

std::vector<Measured> runTogether(const std::vector<Load>& loads, const std::uint32_t seconds) noexcept
{
  std::vector<std::unique_ptr<GroupTotals>> totals;
  for (std::uint64_t group = 0; group < loads.size(); ++group)
  {
    totals.push_back(std::make_unique<GroupTotals>());
  }

  std::atomic<bool> stop{false};
  std::vector<std::thread> threads;
  const std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();
  for (std::uint64_t group = 0; group < loads.size(); ++group)
  {
    const Load& load         = loads.at(group);
    GroupTotals& groupTotals = *totals.at(group);
    for (std::uint32_t thread = 0; thread < load.threads; ++thread)
    {
      threads.emplace_back(
        [&load, &groupTotals, &stop, thread]() noexcept
        {
          callUntilStopped(load, groupTotals, stop, thread);
        });
    }
  }

  std::this_thread::sleep_for(std::chrono::seconds(seconds));
  stop = true;
  for (std::thread& thread : threads)
  {
    thread.join();
  }

  const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
  std::vector<Measured> measured;
  for (std::uint64_t group = 0; group < loads.size(); ++group)
  {
    GroupTotals& groupTotals = *totals.at(group);
    std::sort(groupTotals.micros.begin(), groupTotals.micros.end());
    measured.push_back({
      .name         = loads.at(group).name,
      .threads      = loads.at(group).threads,
      .calls        = groupTotals.calls.load(),
      .posted       = groupTotals.posted.load(),
      .failed       = groupTotals.failed.load(),
      .seconds      = elapsed,
      .p50Ms        = percentileMs(groupTotals.micros, 50),
      .p99Ms        = percentileMs(groupTotals.micros, 99),
      .firstFailure = groupTotals.firstFailure,
    });
  }

  return measured;
}

void report(const Measured& measured) noexcept
{
  std::ostringstream line;
  line << "[  load    ] " << std::left << std::setw(40) << measured.name << std::right << " threads " << std::setw(3) << measured.threads << ": "
       << std::setw(7) << std::fixed << std::setprecision(0) << static_cast<double>(measured.posted) / measured.seconds << " ops/s";
  if (measured.calls != measured.posted + measured.failed || measured.calls == 0)
  {
    line << " (" << std::setprecision(0) << static_cast<double>(measured.calls) / measured.seconds << " calls/s)";
  }

  line << "   p50 " << std::setw(7) << std::setprecision(2) << measured.p50Ms << " ms   p99 " << std::setw(8) << measured.p99Ms << " ms";
  if (measured.failed > 0)
  {
    line << "   failed " << measured.failed << " (" << measured.firstFailure << ")";
  }

  std::cout << line.str() << std::endl;
}

} // namespace ledger::test
