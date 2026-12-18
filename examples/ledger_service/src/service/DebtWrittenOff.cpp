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
  const MoneyConfig& moneyConfig = request.moneyConfig();
  const Account debtAccount      = ledger::operations::getPlayerDebtAccount(request.playerId(), moneyConfig);
  const Account badDebtAccount   = ledger::operations::getHouseBadDebtExpenseAccount(moneyConfig, request.playerId());
  return ledger::operations::getJournalEntrySpec(
    {
      .operationId      = ledger::LedgerOperation::DebtWrittenOff,
      .operationVersion = ledger::chart::version1(),
      .reasonId         = ledger::UpdateBalanceReason::DebtWrittenOff,
      .idempotencyKey   = request.idempotencyKey(),
      .actor            = request.actor(),
      .comment          = request.comment(),
      .reads            = {debtAccount, badDebtAccount},
      .plannerInput     = request.playerId().toString(),
    },
    [debtAccount, badDebtAccount](const ledger::BalanceView& balances) noexcept
    {
      const ledger::Cents owed = ledger::operations::payments::getDebt(balances, debtAccount);

      return owed == 0 ? ledger::rejected("no debt to write off")
                       : ledger::operations::moves({ledger::operations::transferIfAny(badDebtAccount, debtAccount, owed)});
    });
}
