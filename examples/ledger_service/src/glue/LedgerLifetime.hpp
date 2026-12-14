#pragma once

// The ledger inside the service, for the service's lifetime: the engine (ledger/), built in
// onInit() over boxpp's pool for the `ledger` PostgreSQL database and dropped in onShutdown().

#include "generated/cpp/service/LedgerService/LedgerService.hpp"
#include "ledger/engine/Ledger.hpp"

namespace ledger_service
{

struct RunningLedger;

// onInit(): the engine over the `ledger` database, posting as "ledger_service". Refuses (false) when
// the chart has errors or the database's catalog tables differ from it — a posting would otherwise
// use ids the database disagrees on.
bool startLedger(LedgerService& service) noexcept;

// onShutdown().
void stopLedger() noexcept;

// The engine. Before startLedger() (or after stopLedger()) it is a ledger without storage: every posting is
// Invalid and every read Failed, so nothing here throws.
ledger::Ledger& engine() noexcept;

// The engine with its catalog and storage, or nullptr before startLedger() (and after stopLedger()).
const RunningLedger* runningLedger() noexcept;

} // namespace ledger_service
