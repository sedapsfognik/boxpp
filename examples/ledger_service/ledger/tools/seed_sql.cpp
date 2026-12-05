// Prints the seed migration (V1.002) generated from the standard catalog.
//   ./ledger_seed_sql > migrations/V1.002__standard_chart.sql
#include "ledger/templates/chart.h"

#include <iostream>

int main()
{
  std::cout << ledger::chart::seedSql(*ledger::chart::standardCatalog());
  return 0;
}
