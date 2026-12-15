#include "ledger/operations/Accounts.hpp"
#include "ledger/operations/JournalEntries.hpp"
#include "ledger/operations/MoneyConfigs.hpp"
#include "ledger/operations/Transfers.hpp"
#include "ledger/operations/chart/LedgerOperationVersions.hpp"
#include "ledger/operations/poker/PokerOperations.hpp"

namespace ledger::operations::poker
{

Result<JournalEntrySpec> waitlistReserved(const PokerWaitlistReserved& request) noexcept
{
  const MoneyConfig moneyConfig  = moneyConfigOf(request.funds());
  const Account availableAccount = playerAvailableAccount(request.player_id(), moneyConfig);
  const Account waitlistAccount  = playerInWaitlistAccount(request.player_id(), moneyConfig, request.waitlist_entry_id());
  return journalEntrySpec({
    .operation_id      = LedgerOperation::PokerWaitlistReserved,
    .operation_version = chart::version1(),
    .reason_id         = UpdateBalanceReason::WaitlistReserve,
    .idempotency_key   = request.idempotency_key(),
    .transfers         = {transfer(availableAccount, waitlistAccount, request.funds().amount())},
  });
}

} // namespace ledger::operations::poker
