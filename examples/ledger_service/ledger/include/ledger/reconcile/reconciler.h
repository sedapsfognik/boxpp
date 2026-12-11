#pragma once

// Asynchronous, incremental invariant checks (proposal §8). Runs as a scheduled job; results go
// to metrics and alerts. Per account it continues from the last verified checkpoint.

#include "ledger/core/catalog.h"
#include "ledger/engine/storage.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace ledger
{

struct Violation
{
  std::string invariant;     // "I1", "I2", ...
  std::uint64_t subject = 0; // account id or journal entry id
  std::string message;
};

struct ReconcileReport
{
  std::vector<Violation> violations = {};
  std::uint64_t accountsChecked     = 0;
  std::uint64_t postingsChecked     = 0;
  std::uint64_t entriesChecked      = 0;
  std::optional<std::string> error  = std::nullopt; // the storage failed: the run stopped there
  // No violations, and the run went through.
  bool clean() const noexcept;
};

struct ReconcileOptions
{
  bool saveCheckpoints        = true;
  JournalEntryId entriesAfter = 0; // entry-level checks (I1, I1b, I5) start after this id
  std::uint64_t batch         = 1000;
  // Optional owner existence check for I10 (e.g. "does this player exist in account_service").
  std::function<bool(OwnerType, OwnerId)> ownerExists;
};

class Reconciler
{
public:
  Reconciler(const Catalog& catalog, StorageReader& storage) noexcept;
  ReconcileReport run(const ReconcileOptions& options = {}) noexcept;

private:
  const Catalog& catalog_;
  StorageReader& storage_;
};

} // namespace ledger
