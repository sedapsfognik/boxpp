#include "ledger/templates/Accounts.hpp"
#include "ledger/templates/JournalEntries.hpp"
#include "ledger/templates/MoneyConfigs.hpp"
#include "ledger/templates/chart/TemplateVersions.hpp"
#include "ledger/templates/other/OtherTemplates.hpp"
#include "ledger/templates/other/SignedTransfer.hpp"

namespace ledger::templates::balance
{

Result<JournalEntrySpec> adjusted(const BalanceAdjusted& request) noexcept
{
  const MoneyConfig moneyConfig = moneyConfigOf(request.funds());
  const Result<TransferLine> adjustment =
    other::signedTransfer(houseManualAdjustmentAccount(moneyConfig), playerAvailableAccount(request.player_id(), moneyConfig), request.funds());
  if (!adjustment.value)
  {
    return Result<JournalEntrySpec>::fail(adjustment.error);
  }
  return journalEntrySpec({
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
