#include "logic/operations/Accounts.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/MoneyConfigs.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "logic/operations/other/OtherOperations.hpp"
#include "logic/operations/other/SignedTransfer.hpp"

namespace ledger::operations::payroll
{

Result<JournalEntrySpec> paid(const PayrollPaid& request) noexcept
{
  const MoneyConfig moneyConfig      = moneyConfigOf(request.funds());
  const Result<TransferLine> payment = other::signedTransfer(
    housePayrollExpenseAccount(moneyConfig, request.player_id()), playerAvailableAccount(request.player_id(), moneyConfig), request.funds());
  if (!payment.value)
  {
    return Result<JournalEntrySpec>::fail(payment.error);
  }

  return journalEntrySpec({
    .operation_id      = LedgerOperation::PayrollPaid,
    .operation_version = chart::version1(),
    .reason_id         = request.reason_id(),
    .idempotency_key   = request.idempotency_key(),
    .transfers         = {*payment.value},
  });
}

} // namespace ledger::operations::payroll
