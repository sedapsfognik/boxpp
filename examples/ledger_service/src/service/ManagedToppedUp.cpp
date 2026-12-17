#include "logic/operations/Accounts.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/MoneyConfigs.hpp"
#include "logic/operations/Transfers.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "logic/operations/other/OtherOperations.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::managedToppedUp(const ManagedToppedUp& request) noexcept
{
  return receiptOfPosting(planManagedToppedUp(request));
}

ledger::Result<ledger::JournalEntrySpec> LedgerService::planManagedToppedUp(const ManagedToppedUp& request) noexcept
{
  const MoneyConfig moneyConfig  = ledger::operations::moneyConfigOf(request.funds());
  const Account floatAccount     = ledger::operations::houseManagedFloatAccount(moneyConfig, request.player_id());
  const Account availableAccount = ledger::operations::playerAvailableAccount(request.player_id(), moneyConfig);
  return ledger::operations::journalEntrySpec({
    .operation_id      = ledger::LedgerOperation::ManagedToppedUp,
    .operation_version = ledger::chart::version1(),
    .reason_id         = ledger::UpdateBalanceReason::ManagedPlayerTopUp,
    .idempotency_key   = request.idempotency_key(),
    .transfers         = {ledger::operations::transfer(floatAccount, availableAccount, request.funds().amount())},
  });
}
