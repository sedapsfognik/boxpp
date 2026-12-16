#include "ledger/operations/Accounts.hpp"
#include "ledger/operations/JournalEntries.hpp"
#include "ledger/operations/MoneyConfigs.hpp"
#include "ledger/operations/chart/LedgerOperationVersions.hpp"
#include "ledger/operations/other/OtherOperations.hpp"
#include "ledger/operations/other/SignedTransfer.hpp"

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
