#include "logic/operations/Accounts.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/MoneyConfigs.hpp"
#include "logic/operations/Transfers.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "logic/operations/other/OtherOperations.hpp"

namespace ledger::operations::managed
{

Result<JournalEntrySpec> toppedUp(const ManagedToppedUp& request) noexcept
{
  const MoneyConfig moneyConfig  = moneyConfigOf(request.funds());
  const Account floatAccount     = houseManagedFloatAccount(moneyConfig, request.player_id());
  const Account availableAccount = playerAvailableAccount(request.player_id(), moneyConfig);
  return journalEntrySpec({
    .operation_id      = LedgerOperation::ManagedToppedUp,
    .operation_version = chart::version1(),
    .reason_id         = UpdateBalanceReason::ManagedPlayerTopUp,
    .idempotency_key   = request.idempotency_key(),
    .transfers         = {transfer(floatAccount, availableAccount, request.funds().amount())},
  });
}

} // namespace ledger::operations::managed
