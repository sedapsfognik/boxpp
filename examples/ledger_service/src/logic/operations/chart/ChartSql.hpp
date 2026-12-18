#pragma once

// The catalog rows of the ledger's migration, generated from the chart and the YAML enums
// (ledger_seed_sql writes them into the migration); a test keeps the migration in step with them.

#include "logic/core/Catalog.hpp"

#include <optional>
#include <string>

namespace ledger::chart
{

// The catalog rows every database starts with: the journal's enum catalogs (ledger_account_status,
// ledger_operation, ledger_reason, ledger_money_type, ledger_currency: every value of each YAML enum)
// and the chart (owner types, account ref types, link types, account types with their notes).
std::string getCatalogRowsSql(const Catalog& catalog) noexcept;

// `migration` with the text between its catalog-rows markers ("-- BEGIN catalog rows…" and
// "-- END catalog rows") replaced by getCatalogRowsSql(); nullopt when it has no markers. The ledger's
// one migration (db/ledger/migrations) holds that block, and a test keeps it equal to this.
std::optional<std::string> withCatalogRows(const std::string& migration, const Catalog& catalog) noexcept;

} // namespace ledger::chart
