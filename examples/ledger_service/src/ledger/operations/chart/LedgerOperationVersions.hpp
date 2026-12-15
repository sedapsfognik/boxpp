#pragma once

#include "LedgerOperationRef.hpp"
#include "ledger/core/ProtocolTypes.hpp"

namespace ledger::chart
{

// Version 1, the version every operation of the chart has.
LedgerOperationVersion version1() noexcept;
// Version 1 of the operation `id`: the reference the catalog knows it by.
LedgerOperationRef version1Of(LedgerOperation id) noexcept;

} // namespace ledger::chart
