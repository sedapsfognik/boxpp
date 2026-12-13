#pragma once

// Asynchronous, incremental invariant checks (proposal §8). Runs as a scheduled job; results go
// to metrics and alerts. Per account it continues from the last verified checkpoint. The options
// and the report are the protocol's models (ReconcileOptions, ReconcileReport, Violation).

#include "ReconcileOptions.hpp"
#include "ReconcileReport.hpp"
#include "ledger/core/Catalog.hpp"
#include "ledger/engine/StorageReader.hpp"
#include "ledger/reconcile/Reconciliation.hpp"

namespace ledger
{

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
