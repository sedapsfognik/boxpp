#include "logic/operations/Accounts.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/MoneyConfigs.hpp"
#include "logic/operations/Transfers.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "logic/operations/other/OtherOperations.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::compensationPaid(const CompensationPaid& request) noexcept
{
  return getReceiptOfPosting(planCompensationPaid(request));
}

ledger::Result<ledger::JournalEntrySpec> LedgerService::planCompensationPaid(const CompensationPaid& request) noexcept
{
  const MoneyConfig moneyConfig  = ledger::operations::getMoneyConfig(request.funds());
  const Account expenseAccount   = ledger::operations::getHouseCompensationExpenseAccount(moneyConfig, request.playerId());
  const Account availableAccount = ledger::operations::getPlayerAvailableAccount(request.playerId(), moneyConfig);
  return ledger::operations::getJournalEntrySpec({
    .operationId      = ledger::LedgerOperation::CompensationPaid,
    .operationVersion = ledger::chart::version1(),
    .reasonId         = request.reasonId(),
    .idempotencyKey   = request.idempotencyKey(),
    .transfers        = {ledger::operations::transfer(expenseAccount, availableAccount, request.funds().amount())},
  });
}
