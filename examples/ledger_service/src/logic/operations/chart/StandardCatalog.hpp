#pragma once

// The standard chart of ledger accounts (proposal §5) and the operation registry (§4): what each
// value of the spec's enums (protocol/spec/enums: OwnerType, AccountRefType, LinkType, AccountType,
// LedgerOperation) means to the engine, as the chart models (protocol/spec/models/chart). Seeded
// into the DB (the migration's catalog rows, chart/ChartSql.hpp).

#include "logic/core/Catalog.hpp"

#include <memory>

namespace ledger::chart
{

std::shared_ptr<Catalog> getStandardCatalog() noexcept;

} // namespace ledger::chart
