#include "logic/operations/casino/CasinoOperations.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::casinoDepositReleased(const CasinoDepositReleased& request) noexcept
{
  return receiptOfPosting(ledger::operations::casino::depositReleased(request));
}
