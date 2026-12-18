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
  const Account availableAccount = ledger::operations::getPlayerAvailableAccount(request.playerId(), request.moneyConfig());
  const Account floatAccount     = ledger::operations::getHouseManagedFloatAccount(request.moneyConfig(), request.playerId());
  return ledger::operations::getJournalEntrySpec(
    {
      .operationId      = ledger::LedgerOperation::ManagedFlushed,
      .operationVersion = ledger::chart::version1(),
      .reasonId         = ledger::UpdateBalanceReason::ManagedPlayerFlushBalance,
      .idempotencyKey   = request.idempotencyKey(),
      .reads            = {availableAccount, floatAccount},
      .plannerInput     = "flush",
    },
    [availableAccount, floatAccount](const ledger::BalanceView& balances) noexcept
    {
      return ledger::operations::moves({ledger::operations::transferIfAny(availableAccount, floatAccount, balances.getBalance(availableAccount))});
    });
}
