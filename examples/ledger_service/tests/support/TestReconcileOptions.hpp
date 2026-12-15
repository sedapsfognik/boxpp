#pragma once

#include "ReconcileOptions.hpp"

namespace ledger::test
{

// The tests' reconciliation: checkpoints saved, every journal entry from the first, 1000 rows at a
// time (the service's come from LedgerSettings).
ReconcileOptions testReconcileOptions() noexcept;

} // namespace ledger::test
