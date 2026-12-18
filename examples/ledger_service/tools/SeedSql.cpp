// Writes the catalog rows into the ledger's migration, between its markers:
//   ./ledger_seed_sql ../db/ledger/migrations/<the migration>.sql
// (the enum catalogs from the YAML enums, the chart from ledger::chart::getStandardCatalog()).
#include "logic/operations/chart/ChartSql.hpp"
#include "logic/operations/chart/StandardCatalog.hpp"

#include <cstdint>
#include <fstream>
#include <iostream>
#include <memory>
#include <optional>
#include <span>
#include <sstream>
#include <string>

#include <boxpp/CheckedAccess.hpp>

int main(int argc, char** argv)
{
  const std::span<char*> args(argv, static_cast<std::uint64_t>(argc < 0 ? 0 : argc)); // main's C signature, as a checked span
  char* const* const path = boxpp::elementAt(args, 1);
  if (!path)
  {
    std::cerr << "usage: ledger_seed_sql <migration.sql>\n";
    return 2;
  }

  const std::shared_ptr<ledger::Catalog> catalog = ledger::chart::getStandardCatalog();
  for (const std::string& error : catalog->getErrors())
  {
    std::cerr << "chart error: " << error << "\n";
  }

  if (!catalog->ok())
  {
    return 1;
  }

  std::stringstream text;
  {
    const std::ifstream in(*path);
    if (!in)
    {
      std::cerr << "can't read " << *path << "\n";
      return 1;
    }

    text << in.rdbuf();
  }

  const std::optional<std::string> written = ledger::chart::withCatalogRows(text.str(), *catalog);
  if (!written)
  {
    std::cerr << *path << " has no catalog-rows markers\n";
    return 1;
  }

  std::ofstream(*path) << *written;
  return 0;
}
