#pragma once

#include "ledger/core/ProtocolTypes.hpp"

#include <cstdint>
#include <map>

namespace ledger::test
{

// What a Scenario run posted: how many steps answered each result.
struct ScenarioStats
{
  std::map<PostingResult, std::uint64_t> results = {};
  std::uint64_t steps                            = 0;
};

} // namespace ledger::test
