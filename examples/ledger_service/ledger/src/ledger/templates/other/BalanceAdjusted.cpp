#include "OtherShared.hpp"
#include "ledger/templates/Chart.hpp"
#include "ledger/templates/other/OtherTemplates.hpp"

namespace ledger::templates::balance
{

R adjusted(const BalanceAdjusted& request) noexcept
{
  const MoneyConfig moneyConfig = moneyConfigOf(request.funds());
  const auto adjustment =
    other::signedTransfer(houseManualAdjustmentAccount(moneyConfig), playerAvailableAccount(request.player_id(), moneyConfig), request.funds());
  if (!adjustment.value)
  {
    return R::fail(adjustment.error);
  }
  return spec({
    .template_id      = JournalTemplate::BalanceAdjusted,
    .template_version = chart::version1(),
    .reason_id        = request.reason_id(),
    .idempotency_key  = request.idempotency_key(),
    .actor            = request.actor(),
    .comment          = request.comment(),
    .transfers        = {*adjustment.value},
  });
}

} // namespace ledger::templates::balance
