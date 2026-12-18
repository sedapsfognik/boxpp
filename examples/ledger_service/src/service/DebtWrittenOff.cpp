#include "logic/core/Plans.hpp"
#include "logic/operations/Accounts.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/Transfers.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "logic/operations/payments/DebtRepayment.hpp"
#include "logic/operations/payments/PaymentsOperations.hpp"
#include "service/LedgerService.hpp"

#include <string>

Receipt LedgerService::debtWrittenOff(const DebtWrittenOff& request) noexcept
{
  return getReceiptOfPosting(planDebtWrittenOff(request));
}

ledger::Result<ledger::JournalEntrySpec> LedgerService::planDebtWrittenOff(const DebtWrittenOff& request) noexcept
{
  const MoneyConfig& moneyConfig = request.money_config();
  const Account debtAccount      = ledger::operations::getPlayerDebtAccount(request.player_id(), moneyConfig);
  const Account badDebtAccount   = ledger::operations::getHouseBadDebtExpenseAccount(moneyConfig, request.player_id());
  return ledger::operations::getJournalEntrySpec(
    {
      .operation_id      = ledger::LedgerOperation::DebtWrittenOff,
      .operation_version = ledger::chart::version1(),
      .reason_id         = ledger::UpdateBalanceReason::DebtWrittenOff,
      .idempotency_key   = request.idempotency_key(),
      .actor             = request.actor(),
      .comment           = request.comment(),
      .reads             = {debtAccount, badDebtAccount},
      .planner_input     = request.player_id().toString(),
    },
    [debtAccount, badDebtAccount](const ledger::BalanceView& balances) noexcept
    {
      const ledger::Cents owed = ledger::operations::payments::getDebt(balances, debtAccount);

      return owed == 0 ? ledger::rejected("no debt to write off")
                       : ledger::operations::moves({ledger::operations::transferIfAny(badDebtAccount, debtAccount, owed)});
    });
}
