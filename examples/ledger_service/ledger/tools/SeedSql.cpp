// Prints a generated migration:
//   ./ledger_seed_sql         > ../db/ledger/migrations/20261205100001_standard_chart.sql   (the chart)
//   ./ledger_seed_sql --enums > ../db/ledger/migrations/20261212120001_enum_catalog_values.sql
//   ./ledger_seed_sql --notes > ../db/ledger/migrations/20261213120000_chart_notes.sql
#include "ledger/operations/chart/ChartSql.hpp"
#include "ledger/operations/chart/StandardCatalog.hpp"

#include <cstdint>
#include <iostream>
#include <memory>
#include <span>
#include <string>

#include <boxpp/CheckedAccess.hpp>

#include <string_view>

int main(int argc, char** argv)
{
  const std::span<char*> args(argv, static_cast<std::uint64_t>(argc < 0 ? 0 : argc)); // main's C signature, as a checked span
  char* const* const option = boxpp::elementAt(args, 1);
  if (option && std::string_view(*option) == "--enums")
  {
    std::cout << ledger::chart::enumCatalogSql();
    return 0;
  }
  const std::shared_ptr<ledger::Catalog> catalog = ledger::chart::standardCatalog();
  for (const std::string& error : catalog->errors())
  {
    std::cerr << "chart error: " << error << "\n";
  }
  if (!catalog->ok())
  {
    return 1;
  }
  if (option && std::string_view(*option) == "--notes")
  {
    std::cout << ledger::chart::chartNotesSql(*catalog);
    return 0;
  }
  std::cout << ledger::chart::seedSql(*catalog);
  return 0;
}
