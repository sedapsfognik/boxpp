#include "ledger/templates/Chart.hpp"
#include "ledger/templates/poker/PokerTemplates.hpp"

namespace ledger::templates::poker
{

Result<JournalEntrySpec> waitlistReserved(const PokerWaitlistReserved& request) noexcept
{
  const MoneyConfig moneyConfig  = moneyConfigOf(request.funds());
  const Account availableAccount = playerAvailableAccount(request.player_id(), moneyConfig);
  const Account waitlistAccount  = playerInWaitlistAccount(request.player_id(), moneyConfig, request.waitlist_entry_id());
  return spec({
    .template_id      = JournalTemplate::PokerWaitlistReserved,
    .template_version = chart::version1(),
    .reason_id        = UpdateBalanceReason::WaitlistReserve,
    .idempotency_key  = request.idempotency_key(),
    .transfers        = {transfer(availableAccount, waitlistAccount, request.funds().amount())},
  });
}

} // namespace ledger::templates::poker
