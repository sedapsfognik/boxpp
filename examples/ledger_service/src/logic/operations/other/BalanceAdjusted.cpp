#include "logic/operations/Accounts.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/MoneyConfigs.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "logic/operations/other/OtherOperations.hpp"
#include "logic/operations/other/SignedTransfer.hpp"

namespace ledger::operations::balance
{

Result<JournalEntrySpec> adjusted(const BalanceAdjusted& request) noexcept
{
  const MoneyConfig moneyConfig         = moneyConfigOf(request.funds());
  const Result<TransferLine> adjustment = other::signedTransfer(
    houseManualAdjustmentAccount(moneyConfig, request.player_id()), playerAvailableAccount(request.player_id(), moneyConfig), request.funds());
  if (!adjustment.value)
  {
    return Result<JournalEntrySpec>::fail(adjustment.error);
  }

  return journalEntrySpec({
    .operation_id      = LedgerOperation::BalanceAdjusted,
    .operation_version = chart::version1(),
    .reason_id         = request.reason_id(),
    .idempotency_key   = request.idempotency_key(),
    .actor             = request.actor(),
    .comment           = request.comment(),
    .transfers         = {*adjustment.value},
  });
}

} // namespace ledger::operations::balance
