#include "logic/operations/other/OtherOperations.hpp"
#include "service/LedgerService.hpp"

// Everything else: opening and adjusting balances, compensation, currency conversion, managed
// accounts, player-to-player transfers, payroll, promo credits, tournaments (src/logic/operations/
// other/), and the reversal of a journal entry, which the engine posts itself (its mirror image).

Receipt LedgerService::balanceAdjusted(const BalanceAdjusted& request) noexcept
{
  return receiptOfPosting(ledger::operations::balance::adjusted(request));
}

Receipt LedgerService::balanceOpened(const BalanceOpened& request) noexcept
{
  return receiptOfPosting(ledger::operations::balance::opened(request));
}

Receipt LedgerService::compensationPaid(const CompensationPaid& request) noexcept
{
  return receiptOfPosting(ledger::operations::compensation::paid(request));
}

Receipt LedgerService::currencyConverted(const CurrencyConverted& request) noexcept
{
  return receiptOfPosting(ledger::operations::currency::converted(request));
}

Receipt LedgerService::entryReversed(const EntryReversed& request) noexcept
{
  return receiptOf(engine().reverse(request.journal_entry_id(), request.reason_id(), request.actor(), request.comment()));
}

Receipt LedgerService::managedFlushed(const ManagedFlushed& request) noexcept
{
  return receiptOfPosting(ledger::operations::managed::flushed(request));
}

Receipt LedgerService::managedToppedUp(const ManagedToppedUp& request) noexcept
{
  return receiptOfPosting(ledger::operations::managed::toppedUp(request));
}

Receipt LedgerService::p2pTransferred(const P2pTransferred& request) noexcept
{
  return receiptOfPosting(ledger::operations::p2p::transferred(request));
}

Receipt LedgerService::payrollPaid(const PayrollPaid& request) noexcept
{
  return receiptOfPosting(ledger::operations::payroll::paid(request));
}

Receipt LedgerService::promoCredited(const PromoCredited& request) noexcept
{
  return receiptOfPosting(ledger::operations::promo::credited(request));
}

Receipt LedgerService::tournamentBoughtIn(const TournamentBoughtIn& request) noexcept
{
  return receiptOfPosting(ledger::operations::tournament::boughtIn(request));
}

Receipt LedgerService::tournamentCashedOut(const TournamentCashedOut& request) noexcept
{
  return receiptOfPosting(ledger::operations::tournament::cashedOut(request));
}

Receipt LedgerService::tournamentClosed(const TournamentClosed& request) noexcept
{
  return receiptOfPosting(ledger::operations::tournament::closed(request));
}

Receipt LedgerService::tournamentPrizeAwarded(const TournamentPrizeAwarded& request) noexcept
{
  return receiptOfPosting(ledger::operations::tournament::prizeAwarded(request));
}

Receipt LedgerService::tournamentRefunded(const TournamentRefunded& request) noexcept
{
  return receiptOfPosting(ledger::operations::tournament::refunded(request));
}
