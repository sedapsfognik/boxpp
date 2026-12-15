#pragma once

#include "support/Load.hpp"
#include "support/Measured.hpp"

#include <cstdint>
#include <vector>

namespace ledger::test
{

// Runs every group at once for `seconds`: each thread calls its group's load in a loop until the
// time is up.
std::vector<Measured> runTogether(const std::vector<Load>& loads, std::uint32_t seconds) noexcept;

// One line on stdout: operations a second, calls a second when a call holds several, the median and
// 99th-percentile call latency, and the failures.
void report(const Measured& measured) noexcept;

} // namespace ledger::test
