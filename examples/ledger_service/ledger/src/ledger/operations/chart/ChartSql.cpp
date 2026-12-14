#include "ledger/operations/chart/ChartSql.hpp"

#include <sstream>

namespace ledger::chart
{

// The header lines of each text name the file it was generated in when its migration was first
// written (ledger/src/operations/chart.cpp). They are part of committed migrations, which are never
// edited, so they keep that name.

namespace
{

// `text` as an SQL string literal.
std::string sqlString(const std::string& text) noexcept
{
  std::string literal = "'";
  for (const char character : text)
  {
    if (character == '\'')
    {
      literal += "''"; // standard SQL: only the quote is doubled
    }
    else
    {
      literal += character;
    }
  }
  return literal + "'";
}

// One catalog table's rows: every value of the enum, in the spec's order.
template<class Enum>
void enumRows(std::ostringstream& sql, const char* table) noexcept
{
  for (const Enum value : ledger_api::allValues<Enum>())
  {
    sql << "INSERT INTO " << table << " (id, code) VALUES (" << std::to_string(ledger_api::toInt(value)) << ", " << sqlString(ledger_api::toStringStd(value))
        << ");\n";
  }
  sql << "\n";
}

} // namespace

std::string enumCatalogSql() noexcept
{
  std::ostringstream sql;
  sql << "-- Generated from the YAML enums (protocol/spec/enums) by ledger::chart::enumCatalogSql()\n"
         "-- (ledger/src/operations/chart.cpp). Do not edit by hand: a test fails when this file and the enums\n"
         "-- differ. Regenerate with ledger_seed_sql --enums.\n\n"
         "-- migrate:up\n";
  enumRows<ledger_api::AccountStatus>(sql, "ledger_account_status");
  enumRows<ledger_api::LedgerOperation>(sql, "ledger_operation");
  enumRows<ledger_api::UpdateBalanceReason>(sql, "ledger_reason");
  enumRows<ledger_api::MoneyType>(sql, "ledger_money_type");
  enumRows<ledger_api::Currency>(sql, "ledger_currency");
  sql << "-- migrate:down\n"
         "DELETE FROM ledger_currency;\n"
         "DELETE FROM ledger_money_type;\n"
         "DELETE FROM ledger_reason;\n"
         "DELETE FROM ledger_operation;\n"
         "DELETE FROM ledger_account_status;\n";
  return sql.str();
}

std::string chartNotesSql(const Catalog& catalog) noexcept
{
  std::ostringstream sql;
  sql << "-- Generated from ledger::chart::standardCatalog() (ledger/src/operations/chart.cpp) by\n"
         "-- ledger::chart::chartNotesSql(). Do not edit by hand: a test fails when this file and the C++ catalog\n"
         "-- differ. Regenerate with ledger_seed_sql --notes. Brings every account type's notes to the chart's\n"
         "-- words, in a database seeded with older ones (20261205100001 seeds the current words).\n\n"
         "-- migrate:up\n";
  for (const auto& [id, definition] : catalog.accountTypes())
  {
    sql << "UPDATE ledger_account_type SET notes = " << sqlString(definition.notes().value()) << " WHERE id = " << std::to_string(ledger_api::toInt(id))
        << ";\n";
  }
  sql << "\n-- migrate:down\n"
         "-- The notes are documentation: rolling back keeps the current words.\n";
  return sql.str();
}

std::string seedSql(const Catalog& catalog) noexcept
{
  std::ostringstream sql;
  sql << "-- Generated from ledger::chart::standardCatalog() (ledger/src/operations/chart.cpp). Do not edit by\n"
         "-- hand: a test fails when this file and the C++ catalog differ. Regenerate with ledger_seed_sql.\n\n"
         "-- migrate:up\n";
  for (const auto& [id, definition] : catalog.ownerTypes())
  {
    sql << "INSERT INTO ledger_owner_type (id, code, has_owner_id) VALUES (" << std::to_string(ledger_api::toInt(id)) << ", "
        << sqlString(definition.code().value()) << ", " << (definition.has_owner_id() ? "TRUE" : "FALSE") << ");\n";
  }
  sql << "\n";
  for (const auto& [id, definition] : catalog.accountRefTypes())
  {
    sql << "INSERT INTO ledger_account_ref_type (id, code) VALUES (" << std::to_string(ledger_api::toInt(id)) << ", " << sqlString(definition.code().value())
        << ");\n";
  }
  sql << "\n";
  for (const auto& [id, definition] : catalog.linkTypes())
  {
    sql << "INSERT INTO ledger_link_type (id, code) VALUES (" << std::to_string(ledger_api::toInt(id)) << ", " << sqlString(definition.code().value())
        << ");\n";
  }
  sql << "\n";
  for (const auto& [id, definition] : catalog.accountTypes())
  {
    sql << "INSERT INTO ledger_account_type (id, code, owner_type_id, ref_type_id, allow_negative, notes) VALUES (" << std::to_string(ledger_api::toInt(id))
        << ", " << sqlString(definition.code().value()) << ", " << std::to_string(ledger_api::toInt(definition.owner_type_id())) << ", "
        << (definition.ref_type_id() ? std::to_string(ledger_api::toInt(*definition.ref_type_id())) : std::string("NULL")) << ", "
        << (definition.allow_negative() ? "TRUE" : "FALSE") << ", " << sqlString(definition.notes().value()) << ");\n";
  }
  sql << "\n-- migrate:down\n"
         "DELETE FROM ledger_account_type;\n"
         "DELETE FROM ledger_link_type;\n"
         "DELETE FROM ledger_account_ref_type;\n"
         "DELETE FROM ledger_owner_type;\n";
  return sql.str();
}

} // namespace ledger::chart
