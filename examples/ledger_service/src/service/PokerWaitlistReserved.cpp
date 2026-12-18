#include "logic/operations/Accounts.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/MoneyConfigs.hpp"
#include "logic/operations/Transfers.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "logic/operations/poker/PokerOperations.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::pokerWaitlistReserved(const PokerWaitlistReserved& request) noexcept
{
  return getReceiptOfPosting(planPokerWaitlistReserved(request));
}

ledger::Result<ledger::JournalEntrySpec> LedgerService::planPokerWaitlistReserved(const PokerWaitlistReserved& request) noexcept
{
  const MoneyConfig moneyConfig  = ledger::operations::getMoneyConfig(request.funds());
  const Account availableAccount = ledger::operations::getPlayerAvailableAccount(request.player_id(), moneyConfig);
  const Account waitlistAccount  = ledger::operations::getPlayerInWaitlistAccount(request.player_id(), moneyConfig, request.waitlist_entry_id());
  return ledger::operations::getJournalEntrySpec({
    .operation_id      = ledger::LedgerOperation::PokerWaitlistReserved,
    .operation_version = ledger::chart::version1(),
    .reason_id         = ledger::UpdateBalanceReason::WaitlistReserve,
    .idempotency_key   = request.idempotency_key(),
    .transfers         = {ledger::operations::transfer(availableAccount, waitlistAccount, request.funds().amount())},
  });
}
