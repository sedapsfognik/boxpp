#include "ledger/templates/Accounts.hpp"
#include "ledger/templates/poker/DrainAndClose.hpp"
#include "ledger/templates/poker/PokerTemplates.hpp"

namespace ledger::templates::poker
{

Result<JournalEntrySpec> waitlistReturned(const PokerWaitlistReturned& request) noexcept
{
  const Account waitlistAccount  = playerInWaitlistAccount(request.player_id(), request.money_config(), request.waitlist_entry_id());
  const Account availableAccount = playerAvailableAccount(request.player_id(), request.money_config());
  return drainAndClose(JournalTemplate::PokerWaitlistReturned,
                       UpdateBalanceReason::WaitlistReturn,
                       request.idempotency_key(),
                       {},
                       waitlistAccount,
                       availableAccount,
                       "waitlist entry");
}

} // namespace ledger::templates::poker
