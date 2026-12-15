#pragma once

// The load tests' settings, from the environment. They measure the machine, not correctness, and
// take minutes, so they run only when asked:
//   LEDGER_LOAD_TEST=1        run them (skipped otherwise)
//   LEDGER_LOAD_SECONDS       each run's length (default 10)
//   LEDGER_LOAD_THREADS       the thread counts, comma-separated (default 1,4,16,32,64)
//   LEDGER_LOAD_HTTP_URL      the HTTP tests' admin server, e.g. http://ledger-load-svc:9181
//                             (HttpLoadTest runs only with it)
//   LEDGER_LOAD_HTTP_API_KEY  its x-api-key

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace ledger::test
{

bool loadTestsEnabled() noexcept;
std::uint32_t loadSeconds() noexcept;
std::vector<std::uint32_t> threadCounts() noexcept;
// The largest of threadCounts().
std::uint32_t mostThreads() noexcept;
std::optional<std::string> httpLoadUrl() noexcept;
std::string httpLoadApiKey() noexcept;

} // namespace ledger::test
