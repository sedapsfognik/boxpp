#pragma once

#include <cstdint>
#include <string>

namespace ledger::test
{

// What one group of a load run did: its calls and operations, and each call's latency.
struct Measured
{
  std::string name;
  std::uint32_t threads = 0;
  std::uint64_t calls   = 0;
  std::uint64_t posted  = 0;
  std::uint64_t failed  = 0;
  double seconds        = 0;
  double p50Ms          = 0;
  double p99Ms          = 0;
  std::string firstFailure;
};

} // namespace ledger::test
