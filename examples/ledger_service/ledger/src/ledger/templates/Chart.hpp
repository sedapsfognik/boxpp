#pragma once

// The standard chart of ledger accounts (proposal §5) and the template registry (§4): what each
// value of the spec's enums means to the engine, as the chart models (protocol/spec/models/chart).
// Seeded into the DB (…_standard_chart.sql).

#include "ledger/core/Catalog.hpp"

#include <memory>
#include <optional>
#include <string>

namespace ledger::chart
{

// The owner/ref/link types, account types and templates are the spec's enums (protocol/spec/enums): OwnerType,
// RefType, LinkType, AccountType, JournalTemplate. The chart below describes each value.

// Version 1 of a template, the version every template of the chart has.
TemplateVersion version1() noexcept;
JournalTemplateRef v1(JournalTemplate id) noexcept;

// Rake attribution (participation rake): not money. Rake raked in money type m is attributed in
// m's rake points money type (RakePointsRealMoney for RealMoney, …), same currency, kRakePointsPerMinor
// points per minor unit. Bonuses read the points and pay money rounded once. Invariant I11 keeps
// the points issued equal to house_rake x kRakePointsPerMinor.
inline constexpr Amount kRakePointsPerMinor = 1'000'000;
// The rake points money config of a raked money config; nullopt for a money type that is never raked.
std::optional<MoneyConfig> rakePointsMoneyConfig(const MoneyConfig& rakedMoneyConfig) noexcept;

std::shared_ptr<Catalog> standardCatalog() noexcept;

// The seed migration (db/ledger/migrations/…_standard_chart.sql) generated from the catalog; a
// test keeps the file in sync.
std::string seedSql(const Catalog& catalog) noexcept;
// The rows of the journal's enum catalogs (ledger_account_status, ledger_journal_template,
// ledger_reason, ledger_money_type, ledger_currency): every value of each YAML enum, its number and
// its name. The migration 20261212120001_enum_catalog_values.sql is this text.
std::string enumCatalogSql() noexcept;
// Every account type's notes set to the chart's words, for a database seeded with older ones. The
// migration 20261213120000_chart_notes.sql is this text.
std::string chartNotesSql(const Catalog& catalog) noexcept;

} // namespace ledger::chart
