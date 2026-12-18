#include "logic/operations/poker/DrainAndClose.hpp"

#include "logic/core/Plans.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/Transfers.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"

namespace ledger::operations::poker
{

Result<JournalEntrySpec> drainAndClose(const LedgerOperation ledgerOperation,
                                       const UpdateBalanceReason reason,
                                       const IdempotencyKey& getIdempotencyKey,
                                       const std::vector<JournalEntryLink>& links,
                                       const Account& fromAccount,
                                       const Account& toAccount,
                                       const std::string& what) noexcept
{
  return getJournalEntrySpec(
    {
      .operation_id      = ledgerOperation,
      .operation_version = chart::version1(),
      .reason_id         = reason,
      .idempotency_key   = idempotencyKey,
      .links             = links,
      .reads             = {fromAccount, toAccount},
      .planner_input     = fromAccount.toJson() + "->" + toAccount.toJson(),
      .close_after       = {fromAccount},
    },
    [fromAccount, toAccount, what](const BalanceView& balances) noexcept
    {
      return balances.getStatus(fromAccount) == AccountStatus::Open ? moves({transferIfAny(fromAccount, toAccount, balances.getBalance(fromAccount))})
                                                                    : rejected(what + ": already closed");
    });
}

} // namespace ledger::operations::poker
