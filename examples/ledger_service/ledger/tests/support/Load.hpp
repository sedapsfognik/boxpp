#pragma once

#include "support/LoadStep.hpp"

#include <cstdint>
#include <functional>
#include <string>

namespace ledger::test
{

// What a group of threads does at once: its name, its thread count, and one call, given the
// thread's number and how many calls it made before.
struct Load
{
  std::string name;
  std::uint32_t threads = 0;
  std::function<LoadStep(std::uint32_t, std::uint64_t)> call;
};

} // namespace ledger::test
