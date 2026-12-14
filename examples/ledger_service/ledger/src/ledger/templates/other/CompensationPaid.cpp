#include "ledger/templates/Accounts.hpp"
#include "ledger/templates/JournalEntries.hpp"
#include "ledger/templates/MoneyConfigs.hpp"
#include "ledger/templates/Transfers.hpp"
#include "ledger/templates/chart/TemplateVersions.hpp"
#include "ledger/templates/other/OtherTemplates.hpp"

namespace ledger::templates::compensation
{

Result<JournalEntrySpec> paid(const CompensationPaid& request) noexcept
{
  const MoneyConfig moneyConfig  = moneyConfigOf(request.funds());
  const Account expenseAccount   = houseCompensationExpenseAccount(moneyConfig);
  const Account availableAccount = playerAvailableAccount(request.player_id(), moneyConfig);
  return journalEntrySpec({
    .template_id      = JournalTemplate::CompensationPaid,
    .template_version = chart::version1(),
    .reason_id        = request.reason_id(),
    .idempotency_key  = request.idempotency_key(),
    .transfers        = {transfer(expenseAccount, availableAccount, request.funds().amount())},
  });
}

} // namespace ledger::templates::compensation
