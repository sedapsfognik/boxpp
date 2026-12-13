#pragma once

// The standard chart of ledger accounts (proposal §5) and the template registry (§4): what each
// value of the spec's enums means to the engine. Seeded into the DB (…_standard_chart.sql).

#include "ledger/core/catalog.h"

#include <memory>
#include <optional>
#include <string>

namespace ledger::chart
{

// The owner/ref/link types, account types and templates are the spec's enums (protocol/spec/enums): OwnerType,
// RefType, LinkType, AccountType, JournalTemplate. The chart below describes each value.

TemplateRef v1(JournalTemplate id) noexcept; // version 1 of a template

// Rake attribution (participation rake): not money. Rake raked in money type m is attributed in
// m's rake points unit (RakePointsRealMoney for RealMoney, …), same currency, kRakePointsPerMinor
// points per minor unit. Bonuses read the points and pay money rounded once. Invariant I11 keeps
// the points issued equal to house_rake x kRakePointsPerMinor.
inline constexpr Amount kRakePointsPerMinor = 1'000'000;
// The rake points unit of a raked unit; nullopt for a money type that is never raked.
std::optional<Unit> rakePointsUnit(const Unit& rake) noexcept;

std::shared_ptr<Catalog> standardCatalog() noexcept;

// The seed migration (db/ledger/migrations/…_standard_chart.sql) generated from the catalog; a
// test keeps the file in sync.
std::string seedSql(const Catalog& catalog) noexcept;
// The rows of the journal's enum catalogs (ledger_account_status, ledger_journal_template,
// ledger_reason, ledger_money_type, ledger_currency): every value of each YAML enum, its number and
// its name. The migration 20261212120001_enum_catalog_values.sql is this text.
std::string enumCatalogSql() noexcept;

// Key helpers.
AccountKey playerKey(AccountType type, OwnerId player, Unit unit, std::string ref = {}) noexcept;
AccountKey houseKey(AccountType type, Unit unit, std::string ref = {}) noexcept; // house, external and pool types (owner 0)

} // namespace ledger::chart
