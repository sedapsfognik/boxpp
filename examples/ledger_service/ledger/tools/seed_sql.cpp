// Prints the seed migration generated from the standard catalog.
//   ./ledger_seed_sql > ../db/ledger/migrations/20261205100001_standard_chart.sql
#include "ledger/templates/chart.h"

#include <iostream>

int main()
{
  const auto catalog = ledger::chart::standardCatalog();
  for (const auto& error : catalog->errors())
  {
    std::cerr << "chart error: " << error << "\n";
  }
  if (!catalog->ok())
  {
    return 1;
  }
  std::cout << ledger::chart::seedSql(*catalog);
  return 0;
}
