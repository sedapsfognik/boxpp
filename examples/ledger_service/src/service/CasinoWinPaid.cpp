#include "logic/operations/casino/CasinoOperations.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::casinoWinPaid(const CasinoWinPaid& request) noexcept
{
  return receiptOfPosting(ledger::operations::casino::winPaid(request));
}
