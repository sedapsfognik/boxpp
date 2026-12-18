#include "logic/operations/Accounts.hpp"
#include "logic/operations/poker/DrainAndClose.hpp"
#include "logic/operations/poker/PokerOperations.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::pokerWaitlistReturned(const PokerWaitlistReturned& request) noexcept
{
  return getReceiptOfPosting(planPokerWaitlistReturned(request));
}

ledger::Result<ledger::JournalEntrySpec> LedgerService::planPokerWaitlistReturned(const PokerWaitlistReturned& request) noexcept
{
  const Account waitlistAccount  = ledger::operations::getPlayerInWaitlistAccount(request.player_id(), request.money_config(), request.waitlist_entry_id());
  const Account availableAccount = ledger::operations::getPlayerAvailableAccount(request.player_id(), request.money_config());
  return ledger::operations::poker::drainAndClose(ledger::LedgerOperation::PokerWaitlistReturned,
                                                  ledger::UpdateBalanceReason::WaitlistReturn,
                                                  request.idempotency_key(),
                                                  {},
                                                  waitlistAccount,
                                                  availableAccount,
                                                  "waitlist entry");
}
