#include "logic/operations/casino/CasinoOperations.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::casinoBonusActivated(const CasinoBonusActivated& request) noexcept
{
  return receiptOfPosting(ledger::operations::casino::bonusActivated(request));
}
