#include "ledger/templates/Accounts.hpp"
#include "ledger/templates/JournalEntries.hpp"
#include "ledger/templates/Transfers.hpp"
#include "ledger/templates/chart/TemplateVersions.hpp"
#include "ledger/templates/other/OtherTemplates.hpp"

namespace ledger::templates::managed
{

Result<JournalEntrySpec> flushed(const ManagedFlushed& request) noexcept
{
  const Account availableAccount = playerAvailableAccount(request.player_id(), request.money_config());
  const Account floatAccount     = houseManagedFloatAccount(request.money_config());
  return journalEntrySpec(
    {
      .template_id      = JournalTemplate::ManagedFlushed,
      .template_version = chart::version1(),
      .reason_id        = UpdateBalanceReason::ManagedPlayerFlushBalance,
      .idempotency_key  = request.idempotency_key(),
      .reads            = {availableAccount, floatAccount},
      .planner_input    = "flush",
    },
    [availableAccount, floatAccount](const BalanceView& balances) noexcept
    {
      return moves({transferIfAny(availableAccount, floatAccount, balances.balance(availableAccount))});
    });
}

} // namespace ledger::templates::managed
