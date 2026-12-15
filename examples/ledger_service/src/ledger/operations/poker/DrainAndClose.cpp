#include "ledger/operations/poker/DrainAndClose.hpp"

#include "ledger/core/JsonText.hpp"
#include "ledger/core/Plans.hpp"
#include "ledger/operations/JournalEntries.hpp"
#include "ledger/operations/Transfers.hpp"
#include "ledger/operations/chart/LedgerOperationVersions.hpp"

namespace ledger::operations::poker
{

Result<JournalEntrySpec> drainAndClose(const LedgerOperation ledgerOperation,
                                       const UpdateBalanceReason reason,
                                       const IdempotencyKey& idempotencyKey,
                                       const std::vector<JournalEntryLink>& links,
                                       const Account& fromAccount,
                                       const Account& toAccount,
                                       const std::string& what) noexcept
{
  return journalEntrySpec(
    {
      .operation_id      = ledgerOperation,
      .operation_version = chart::version1(),
      .reason_id         = reason,
      .idempotency_key   = idempotencyKey,
      .links             = links,
      .reads             = {fromAccount, toAccount},
      .planner_input     = jsonText(fromAccount) + "->" + jsonText(toAccount),
      .close_after       = {fromAccount},
    },
    [fromAccount, toAccount, what](const BalanceView& balances) noexcept
    {
      return balances.status(fromAccount) == AccountStatus::Open ? moves({transferIfAny(fromAccount, toAccount, balances.balance(fromAccount))})
                                                                 : rejected(what + ": already closed");
    });
}

} // namespace ledger::operations::poker
