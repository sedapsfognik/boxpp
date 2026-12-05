// Prints the service's protocol enums of the chart, generated from the standard catalog:
//   ./ledger_protocol_enums AccountType     > ../protocol/spec/enums/AccountType.yaml
//   ./ledger_protocol_enums JournalTemplate > ../protocol/spec/enums/JournalTemplate.yaml
#include "ledger/templates/chart.h"

#include <iostream>
#include <string>

int main(int argc, char** argv)
{
  const std::string which = argc == 2 ? argv[1] : "";
  const auto catalog      = ledger::chart::standardCatalog();
  if (which == "AccountType")
    std::cout << ledger::chart::accountTypeEnumYaml(*catalog);
  else if (which == "JournalTemplate")
    std::cout << ledger::chart::journalTemplateEnumYaml(*catalog);
  else
  {
    std::cerr << "usage: ledger_protocol_enums AccountType|JournalTemplate\n";
    return 2;
  }
  return 0;
}
