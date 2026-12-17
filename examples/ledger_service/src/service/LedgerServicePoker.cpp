#include "logic/operations/poker/PokerOperations.hpp"
#include "service/LedgerService.hpp"

// Poker: buy-ins and cash-outs at a table, a hand's result, rakeback, the waitlist. Each operation
// (src/logic/operations/poker/) posted as one journal entry, answered as its item's Receipt.

Receipt LedgerService::pokerBoughtIn(const PokerBoughtIn& request) noexcept
{
  return receiptOfPosting(ledger::operations::poker::boughtIn(request));
}

Receipt LedgerService::pokerCashedOut(const PokerCashedOut& request) noexcept
{
  return receiptOfPosting(ledger::operations::poker::cashedOut(request));
}

Receipt LedgerService::pokerHandNetsSettled(const PokerHandNetsSettled& request) noexcept
{
  return receiptOfPosting(ledger::operations::poker::handNetsSettled(request));
}

Receipt LedgerService::pokerRakebackPaid(const PokerRakebackPaid& request) noexcept
{
  return receiptOfPosting(ledger::operations::poker::rakebackPaid(request));
}

Receipt LedgerService::pokerRestored(const PokerRestored& request) noexcept
{
  return receiptOfPosting(ledger::operations::poker::restored(request));
}

Receipt LedgerService::pokerWaitlistReserved(const PokerWaitlistReserved& request) noexcept
{
  return receiptOfPosting(ledger::operations::poker::waitlistReserved(request));
}

Receipt LedgerService::pokerWaitlistReturned(const PokerWaitlistReturned& request) noexcept
{
  return receiptOfPosting(ledger::operations::poker::waitlistReturned(request));
}
