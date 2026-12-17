#include "logic/operations/poker/PokerOperations.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::pokerWaitlistReserved(const PokerWaitlistReserved& request) noexcept
{
  return receiptOfPosting(ledger::operations::poker::waitlistReserved(request));
}
