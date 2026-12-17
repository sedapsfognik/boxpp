#include "logic/operations/casino/CasinoOperations.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::casinoBonusSettled(const CasinoBonusSettled& request) noexcept
{
  return receiptOfPosting(ledger::operations::casino::bonusSettled(request));
}
