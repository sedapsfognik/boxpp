#include "ledger/templates/Accounts.hpp"
#include "ledger/templates/JournalEntries.hpp"
#include "ledger/templates/MoneyConfigs.hpp"
#include "ledger/templates/Transfers.hpp"
#include "ledger/templates/chart/TemplateVersions.hpp"
#include "ledger/templates/other/OtherTemplates.hpp"

namespace ledger::templates::managed
{

Result<JournalEntrySpec> toppedUp(const ManagedToppedUp& request) noexcept
{
  const MoneyConfig moneyConfig  = moneyConfigOf(request.funds());
  const Account floatAccount     = houseManagedFloatAccount(moneyConfig);
  const Account availableAccount = playerAvailableAccount(request.player_id(), moneyConfig);
  return journalEntrySpec({
    .template_id      = JournalTemplate::ManagedToppedUp,
    .template_version = chart::version1(),
    .reason_id        = UpdateBalanceReason::ManagedPlayerTopUp,
    .idempotency_key  = request.idempotency_key(),
    .transfers        = {transfer(floatAccount, availableAccount, request.funds().amount())},
  });
}

} // namespace ledger::templates::managed
