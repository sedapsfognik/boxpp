#include "ledger/operations/Accounts.hpp"
#include "ledger/operations/JournalEntries.hpp"
#include "ledger/operations/Transfers.hpp"
#include "ledger/operations/chart/LedgerOperationVersions.hpp"
#include "ledger/operations/other/OtherOperations.hpp"

namespace ledger::operations::managed
{

Result<JournalEntrySpec> flushed(const ManagedFlushed& request) noexcept
{
  const Account availableAccount = playerAvailableAccount(request.player_id(), request.money_config());
  const Account floatAccount     = houseManagedFloatAccount(request.money_config(), request.player_id());
  return journalEntrySpec(
    {
      .operation_id      = LedgerOperation::ManagedFlushed,
      .operation_version = chart::version1(),
      .reason_id         = UpdateBalanceReason::ManagedPlayerFlushBalance,
      .idempotency_key   = request.idempotency_key(),
      .reads             = {availableAccount, floatAccount},
      .planner_input     = "flush",
    },
    [availableAccount, floatAccount](const BalanceView& balances) noexcept
    {
      return moves({transferIfAny(availableAccount, floatAccount, balances.balance(availableAccount))});
    });
}

} // namespace ledger::operations::managed
