#include "OtherShared.hpp"
#include "ledger/templates/Chart.hpp"
#include "ledger/templates/other/OtherTemplates.hpp"

namespace ledger::templates::managed
{

R flushed(const ManagedFlushed& request) noexcept
{
  const Account availableAccount = playerAvailableAccount(request.player_id(), request.money_config());
  const Account floatAccount     = houseManagedFloatAccount(request.money_config());
  return spec(
    {
      .template_id      = JournalTemplate::ManagedFlushed,
      .template_version = chart::version1(),
      .reason_id        = UpdateBalanceReason::ManagedPlayerFlushBalance,
      .idempotency_key  = request.idempotency_key(),
      .reads            = {availableAccount, floatAccount},
      .planner_input    = "flush",
    },
    [availableAccount, floatAccount](const BalanceView& view) noexcept
    {
      return moves({transferIfAny(availableAccount, floatAccount, view.balance(availableAccount))});
    });
}

} // namespace ledger::templates::managed
