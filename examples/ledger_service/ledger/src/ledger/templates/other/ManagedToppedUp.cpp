#include "OtherShared.hpp"
#include "ledger/templates/Chart.hpp"
#include "ledger/templates/other/OtherTemplates.hpp"

namespace ledger::templates::managed
{

R toppedUp(const ManagedToppedUp& request) noexcept
{
  const MoneyConfig moneyConfig  = moneyConfigOf(request.funds());
  const Account floatAccount     = houseManagedFloatAccount(moneyConfig);
  const Account availableAccount = playerAvailableAccount(request.player_id(), moneyConfig);
  return spec({
    .template_id      = JournalTemplate::ManagedToppedUp,
    .template_version = chart::version1(),
    .reason_id        = UpdateBalanceReason::ManagedPlayerTopUp,
    .idempotency_key  = request.idempotency_key(),
    .transfers        = {transfer(floatAccount, availableAccount, request.funds().amount())},
  });
}

} // namespace ledger::templates::managed
