#pragma once

// The chart's migrations, generated from the catalog and the YAML enums (ledger_seed_sql prints
// them); a test keeps each migration file in sync with its text.

#include "ledger/core/Catalog.hpp"

#include <string>

namespace ledger::chart
{

// The seed migration (db/ledger/migrations/…_standard_chart.sql) generated from the catalog.
std::string seedSql(const Catalog& catalog) noexcept;
// The rows of the journal's enum catalogs (ledger_account_status, ledger_journal_template,
// ledger_reason, ledger_money_type, ledger_currency): every value of each YAML enum, its number and
// its name. The migration 20261212120001_enum_catalog_values.sql is this text.
std::string enumCatalogSql() noexcept;
// Every account type's notes set to the chart's words, for a database seeded with older ones. The
// migration 20261213120000_chart_notes.sql is this text.
std::string chartNotesSql(const Catalog& catalog) noexcept;

} // namespace ledger::chart
