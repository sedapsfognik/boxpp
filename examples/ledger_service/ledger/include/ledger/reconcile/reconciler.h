#pragma once

// Asynchronous, incremental invariant checks (proposal §8). Runs as a scheduled job; results go
// to metrics and alerts. Per account it continues from the last verified checkpoint.

#include "ledger/core/catalog.h"
#include "ledger/engine/storage.h"

#include <functional>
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
  std::vector<Violation> violations;
  std::size_t accountsChecked = 0;
  std::size_t postingsChecked = 0;
  std::size_t entriesChecked  = 0;
  bool clean() const;
};

struct ReconcileOptions
{
  bool saveCheckpoints        = true;
  JournalEntryId entriesAfter = 0; // entry-level checks (I1, I1b, I5) start after this id
  std::size_t batch           = 1000;
  // Optional owner existence check for I10 (e.g. "does this player exist in account_service").
  std::function<bool(OwnerKindId, OwnerId)> ownerExists;
};

class Reconciler
{
public:
  Reconciler(const Catalog& catalog, StorageReader& storage);
  ReconcileReport run(const ReconcileOptions& options = {});

private:
  const Catalog& catalog_;
  StorageReader& storage_;
};

} // namespace ledger
