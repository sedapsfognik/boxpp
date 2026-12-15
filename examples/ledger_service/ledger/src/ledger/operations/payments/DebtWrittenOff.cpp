#include "ledger/core/Plans.hpp"
#include "ledger/operations/Accounts.hpp"
#include "ledger/operations/JournalEntries.hpp"
#include "ledger/operations/Transfers.hpp"
#include "ledger/operations/chart/LedgerOperationVersions.hpp"
#include "ledger/operations/payments/DebtRepayment.hpp"
#include "ledger/operations/payments/PaymentsOperations.hpp"

#include <string>

namespace ledger::operations::debt
{

Result<JournalEntrySpec> writtenOff(const DebtWrittenOff& request) noexcept
{
  const MoneyConfig& moneyConfig = request.money_config();
  const Account debtAccount      = playerDebtAccount(request.player_id(), moneyConfig);
  const Account badDebtAccount   = houseBadDebtExpenseAccount(moneyConfig, request.player_id());
  return journalEntrySpec(
    {
      .operation_id      = LedgerOperation::DebtWrittenOff,
      .operation_version = chart::version1(),
      .reason_id         = UpdateBalanceReason::DebtWrittenOff,
      .idempotency_key   = request.idempotency_key(),
      .actor             = request.actor(),
      .comment           = request.comment(),
      .reads             = {debtAccount, badDebtAccount},
      .planner_input     = request.player_id().toString(),
    },
    [debtAccount, badDebtAccount](const BalanceView& balances) noexcept
    {
      const Cents owed = payments::debtOf(balances, debtAccount);
      return owed == 0 ? rejected("no debt to write off") : moves({transferIfAny(badDebtAccount, debtAccount, owed)});
    });
}

} // namespace ledger::operations::debt
