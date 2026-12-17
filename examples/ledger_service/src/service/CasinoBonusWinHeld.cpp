#include "logic/operations/casino/CasinoOperations.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::casinoBonusWinHeld(const CasinoBonusWinHeld& request) noexcept
{
  return receiptOfPosting(ledger::operations::casino::bonusWinHeld(request));
}
