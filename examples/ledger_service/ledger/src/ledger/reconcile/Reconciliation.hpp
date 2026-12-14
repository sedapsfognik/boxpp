#pragma once

#include "ReconcileOptions.hpp"
#include "ledger/core/ProtocolTypes.hpp"

#include <functional>

namespace ledger
{

// A reconciliation run's options (the protocol's ReconcileOptions), and the owner check a model
// can't hold (none: owners aren't checked).
struct Reconciliation : ReconcileOptions
{
  // Whether an owner exists outside the ledger (e.g. "does this player exist in account_service"),
  // for invariant I10.
  using OwnerExists = std::function<bool(OwnerType, const OwnerId&)>;

  Reconciliation(ReconcileOptions options, OwnerExists exists = nullptr) noexcept;

  OwnerExists ownerExists = nullptr;
};

} // namespace ledger
