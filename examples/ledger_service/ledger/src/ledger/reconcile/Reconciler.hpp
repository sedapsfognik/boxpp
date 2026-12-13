#pragma once

// Asynchronous, incremental invariant checks (proposal §8). Runs as a scheduled job; results go
// to metrics and alerts. Per account it continues from the last verified checkpoint. The options
// and the report are the protocol's models (ReconcileOptions, ReconcileReport, Violation).

#include "ReconcileOptions.hpp"
#include "ReconcileReport.hpp"
#include "Violation.hpp"
#include "ledger/core/Catalog.hpp"
#include "ledger/engine/Storage.hpp"

#include <functional>
#include <utility>

namespace ledger
{

// Whether an owner exists outside the ledger (e.g. "does this player exist in account_service"),
// for invariant I10.
using OwnerExists = std::function<bool(OwnerType, const OwnerId&)>;

// A run's options, and the owner check a model can't hold (none: owners aren't checked).
struct Reconciliation : ReconcileOptions
{
  OwnerExists ownerExists = nullptr;

  Reconciliation(ReconcileOptions options, OwnerExists exists = nullptr) noexcept : ReconcileOptions(std::move(options)), ownerExists(std::move(exists))
  {
  }
};

// The usual run: checkpoints saved, every journal entry from the first, 1000 rows at a time.
ReconcileOptions defaultReconcileOptions() noexcept;

// No violations, and the run went through.
bool clean(const ReconcileReport& report) noexcept;

class Reconciler
{
public:
  Reconciler(const Catalog& catalog, StorageReader& storage) noexcept;
  ReconcileReport run(const Reconciliation& reconciliation) noexcept;
  ReconcileReport run(const ReconcileOptions& options) noexcept;
  ReconcileReport run() noexcept; // defaultReconcileOptions()

private:
  const Catalog& catalog_;
  StorageReader& storage_;
};

} // namespace ledger
