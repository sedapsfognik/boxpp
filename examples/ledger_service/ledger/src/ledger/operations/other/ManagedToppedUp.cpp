#include "ledger/operations/Accounts.hpp"
#include "ledger/operations/JournalEntries.hpp"
#include "ledger/operations/MoneyConfigs.hpp"
#include "ledger/operations/Transfers.hpp"
#include "ledger/operations/chart/LedgerOperationVersions.hpp"
#include "ledger/operations/other/OtherOperations.hpp"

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
