#pragma once

#include "generated/cpp/models/core/RolledBack.hpp"
#include "generated/cpp/types/JournalEntryId.hpp"

#include <optional>
#include <string>
#include <vector>

namespace ledger_service
{

// The legs of the casino callbacks a rollback names (their journal entries are found by the
// callback id link). `missing` is the first id no journal entry has; `unavailable` says why the
// ledger couldn't be read.
struct CasinoLegs
{
  std::vector<RolledBack> legs = {};
  // The callbacks' journal entries: a rollback acts on each once.
  std::vector<ledger_api::JournalEntryId> journalEntries = {};
  std::string missing                                    = {};
  std::optional<std::string> unavailable                 = std::nullopt;
};

} // namespace ledger_service
