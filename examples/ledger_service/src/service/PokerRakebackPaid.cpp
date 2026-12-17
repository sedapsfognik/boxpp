#include "logic/operations/poker/PokerOperations.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::pokerRakebackPaid(const PokerRakebackPaid& request) noexcept
{
  return receiptOfPosting(ledger::operations::poker::rakebackPaid(request));
}
