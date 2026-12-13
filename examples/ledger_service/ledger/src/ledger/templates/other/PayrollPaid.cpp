#include "OtherShared.hpp"
#include "ledger/templates/Chart.hpp"
#include "ledger/templates/other/OtherTemplates.hpp"

namespace ledger::templates::payroll
{

R paid(const PayrollPaid& request) noexcept
{
  const MoneyConfig moneyConfig = moneyConfigOf(request.funds());
  const auto payment =
    other::signedTransfer(housePayrollExpenseAccount(moneyConfig), playerAvailableAccount(request.player_id(), moneyConfig), request.funds());
  if (!payment.value)
  {
    return R::fail(payment.error);
  }
  return spec({
    .template_id      = JournalTemplate::PayrollPaid,
    .template_version = chart::version1(),
    .reason_id        = request.reason_id(),
    .idempotency_key  = request.idempotency_key(),
    .transfers        = {*payment.value},
  });
}

} // namespace ledger::templates::payroll
