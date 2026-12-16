#pragma once

#include <cstdint>
#include <string>

namespace ledger::test
{

// What one call of a load did: an engine posting is one operation, an HTTP batch as many as it held.
struct LoadStep
{
  std::uint64_t posted = 0;
  std::uint64_t failed = 0;
  std::string error; // the first error's words, when one failed
};

} // namespace ledger::test
