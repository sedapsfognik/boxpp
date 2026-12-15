#pragma once

// The load tests' settings, from the environment. They measure the machine, not correctness, and
// take minutes, so they run only when asked:
//   LEDGER_LOAD_TEST=1        run them (skipped otherwise)
//   LEDGER_LOAD_SECONDS       each run's length (default 10)
//   LEDGER_LOAD_THREADS       the thread counts, comma-separated (default 1,4,16,32,64)
// The HTTP load test of a running service is k6's: tests/load/.

#include <cstdint>
#include <vector>

namespace ledger::test
{

bool loadTestsEnabled() noexcept;
std::uint32_t loadSeconds() noexcept;
std::vector<std::uint32_t> threadCounts() noexcept;
// The largest of threadCounts().
std::uint32_t mostThreads() noexcept;

} // namespace ledger::test
