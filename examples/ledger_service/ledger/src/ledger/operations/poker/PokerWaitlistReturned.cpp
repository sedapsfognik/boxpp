#include "ledger/operations/Accounts.hpp"
#include "ledger/operations/poker/DrainAndClose.hpp"
#include "ledger/operations/poker/PokerOperations.hpp"

namespace ledger::operations::poker
{

Result<JournalEntrySpec> waitlistReturned(const PokerWaitlistReturned& request) noexcept
{
  const Account waitlistAccount  = playerInWaitlistAccount(request.player_id(), request.money_config(), request.waitlist_entry_id());
  const Account availableAccount = playerAvailableAccount(request.player_id(), request.money_config());
  return drainAndClose(LedgerOperation::PokerWaitlistReturned,
                       UpdateBalanceReason::WaitlistReturn,
                       request.idempotency_key(),
                       {},
                       waitlistAccount,
                       availableAccount,
                       "waitlist entry");
}

} // namespace ledger::operations::poker
