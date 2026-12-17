#include "logic/operations/casino/CasinoOperations.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::casinoBetPlaced(const CasinoBetPlaced& request) noexcept
{
  return receiptOfPosting(ledger::operations::casino::betPlaced(request));
}
