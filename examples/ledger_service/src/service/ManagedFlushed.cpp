#include "logic/operations/Accounts.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/Transfers.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "logic/operations/other/OtherOperations.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::managedFlushed(const ManagedFlushed& request) noexcept
{
  return getReceiptOfPosting(planManagedFlushed(request));
}

ledger::Result<ledger::JournalEntrySpec> LedgerService::planManagedFlushed(const ManagedFlushed& request) noexcept
{
  const Account availableAccount = ledger::operations::getPlayerAvailableAccount(request.player_id(), request.money_config());
  const Account floatAccount     = ledger::operations::getHouseManagedFloatAccount(request.money_config(), request.player_id());
  return ledger::operations::getJournalEntrySpec(
    {
      .operation_id      = ledger::LedgerOperation::ManagedFlushed,
      .operation_version = ledger::chart::version1(),
      .reason_id         = ledger::UpdateBalanceReason::ManagedPlayerFlushBalance,
      .idempotency_key   = request.idempotency_key(),
      .reads             = {availableAccount, floatAccount},
      .planner_input     = "flush",
    },
    [availableAccount, floatAccount](const ledger::BalanceView& balances) noexcept
    {
      return ledger::operations::moves({ledger::operations::transferIfAny(availableAccount, floatAccount, balances.getBalance(availableAccount))});
    });
}
