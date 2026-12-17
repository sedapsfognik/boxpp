#include "logic/operations/poker/PokerOperations.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::pokerHandNetsSettled(const PokerHandNetsSettled& request) noexcept
{
  return receiptOfPosting(ledger::operations::poker::handNetsSettled(request));
}
