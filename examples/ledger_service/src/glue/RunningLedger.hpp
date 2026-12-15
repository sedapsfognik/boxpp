#pragma once

#include "ledger/core/Catalog.hpp"
#include "ledger/engine/Ledger.hpp"
#include "ledger/engine/Storage.hpp"

#include <memory>

namespace ledger_service
{

// The engine and what it runs on, for the service's lifetime: built by startLedger() in onInit(),
// dropped by stopLedger() in onShutdown() (src/glue/LedgerLifetime.hpp).
struct RunningLedger
{
  std::shared_ptr<const ledger::Catalog> catalog = nullptr;
  // The `ledger` PostgreSQL database, behind the engine's storage interface.
  std::shared_ptr<ledger::Storage> storage = nullptr;
  // The `ledger_replica` database: what reconciliation reads.
  std::shared_ptr<ledger::Storage> replica = nullptr;
  std::unique_ptr<ledger::Ledger> ledger   = nullptr;
};

} // namespace ledger_service
