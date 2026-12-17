#include "logic/operations/poker/PokerOperations.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::pokerRestored(const PokerRestored& request) noexcept
{
  return receiptOfPosting(ledger::operations::poker::restored(request));
}
