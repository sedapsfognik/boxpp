#include "ledger/operations/Accounts.hpp"
#include "ledger/operations/JournalEntries.hpp"
#include "ledger/operations/MoneyConfigs.hpp"
#include "ledger/operations/chart/LedgerOperationVersions.hpp"
#include "ledger/operations/other/OtherOperations.hpp"
#include "ledger/operations/other/SignedTransfer.hpp"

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
