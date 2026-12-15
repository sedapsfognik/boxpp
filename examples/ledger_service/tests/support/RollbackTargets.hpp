#pragma once

#include "RolledBack.hpp"
#include "ledger/core/ProtocolTypes.hpp"

#include <vector>

namespace ledger::test
{

// What a rollback of casino callbacks acts on: their legs and their journal entries, as the handler
// looks them up.
struct RollbackTargets
{
  std::vector<RolledBack> legs        = {};
  std::vector<JournalEntryId> entries = {};
};

} // namespace ledger::test
