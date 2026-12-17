#include "logic/operations/poker/PokerOperations.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::pokerBoughtIn(const PokerBoughtIn& request) noexcept
{
  return receiptOfPosting(ledger::operations::poker::boughtIn(request));
}
