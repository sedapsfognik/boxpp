#include "ledger/templates/Accounts.hpp"
#include "ledger/templates/JournalEntries.hpp"
#include "ledger/templates/MoneyConfigs.hpp"
#include "ledger/templates/chart/TemplateVersions.hpp"
#include "ledger/templates/other/OtherTemplates.hpp"
#include "ledger/templates/other/SignedTransfer.hpp"

namespace ledger::templates::payroll
{

Result<JournalEntrySpec> paid(const PayrollPaid& request) noexcept
{
  const MoneyConfig moneyConfig = moneyConfigOf(request.funds());
  const Result<TransferLine> payment =
    other::signedTransfer(housePayrollExpenseAccount(moneyConfig), playerAvailableAccount(request.player_id(), moneyConfig), request.funds());
  if (!payment.value)
  {
    return Result<JournalEntrySpec>::fail(payment.error);
  }
  return journalEntrySpec({
    .template_id      = JournalTemplate::PayrollPaid,
    .template_version = chart::version1(),
    .reason_id        = request.reason_id(),
    .idempotency_key  = request.idempotency_key(),
    .transfers        = {*payment.value},
  });
}

} // namespace ledger::templates::payroll
