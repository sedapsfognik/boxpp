#include "logic/operations/poker/PokerOperations.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::pokerWaitlistReturned(const PokerWaitlistReturned& request) noexcept
{
  return receiptOfPosting(ledger::operations::poker::waitlistReturned(request));
}
