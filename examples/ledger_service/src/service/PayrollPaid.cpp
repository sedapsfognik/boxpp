#include "logic/operations/Accounts.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/MoneyConfigs.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "logic/operations/other/OtherOperations.hpp"
#include "logic/operations/other/SignedTransfer.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::payrollPaid(const PayrollPaid& request) noexcept
{
  return getReceiptOfPosting(planPayrollPaid(request));
}

ledger::Result<ledger::JournalEntrySpec> LedgerService::planPayrollPaid(const PayrollPaid& request) noexcept
{
  const MoneyConfig moneyConfig = ledger::operations::getMoneyConfig(request.funds());

  const ledger::Result<TransferLine> payment =
    ledger::operations::other::getSignedTransfer(ledger::operations::getHousePayrollExpenseAccount(moneyConfig, request.player_id()),
                                                 ledger::operations::getPlayerAvailableAccount(request.player_id(), moneyConfig),
                                                 request.funds());

  if (!payment.value)
  {
    return ledger::Result<ledger::JournalEntrySpec>::fail(payment.error);
  }

  return ledger::operations::getJournalEntrySpec({
    .operation_id      = ledger::LedgerOperation::PayrollPaid,
    .operation_version = ledger::chart::version1(),
    .reason_id         = request.reason_id(),
    .idempotency_key   = request.idempotency_key(),
    .transfers         = {*payment.value},
  });
}
