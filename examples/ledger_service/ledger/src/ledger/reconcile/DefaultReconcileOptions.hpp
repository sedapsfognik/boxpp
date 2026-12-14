#pragma once

#include "ReconcileOptions.hpp"

namespace ledger
{

// The usual run: checkpoints saved, every journal entry from the first, 1000 rows at a time.
ReconcileOptions defaultReconcileOptions() noexcept;

} // namespace ledger
