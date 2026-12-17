#include "logic/operations/casino/CasinoOperations.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::casinoDepositReserved(const CasinoDepositReserved& request) noexcept
{
  return receiptOfPosting(ledger::operations::casino::depositReserved(request));
}
