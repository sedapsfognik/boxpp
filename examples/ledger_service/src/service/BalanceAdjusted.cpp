#include "logic/operations/Accounts.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/MoneyConfigs.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "logic/operations/other/OtherOperations.hpp"
#include "logic/operations/other/SignedTransfer.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::balanceAdjusted(const BalanceAdjusted& request) noexcept
{
  return getReceiptOfPosting(planBalanceAdjusted(request));
}

ledger::Result<ledger::JournalEntrySpec> LedgerService::planBalanceAdjusted(const BalanceAdjusted& request) noexcept
{
  const MoneyConfig moneyConfig = ledger::operations::getMoneyConfig(request.funds());

  const ledger::Result<TransferLine> adjustment =
    ledger::operations::other::getSignedTransfer(ledger::operations::getHouseManualAdjustmentAccount(moneyConfig, request.playerId()),
                                                 ledger::operations::getPlayerAvailableAccount(request.playerId(), moneyConfig),
                                                 request.funds());

  if (!adjustment.value)
  {
    return ledger::Result<ledger::JournalEntrySpec>::fail(adjustment.error);
  }

  return ledger::operations::getJournalEntrySpec({
    .operationId      = ledger::LedgerOperation::BalanceAdjusted,
    .operationVersion = ledger::chart::version1(),
    .reasonId         = request.reasonId(),
    .idempotencyKey   = request.idempotencyKey(),
    .actor            = request.actor(),
    .comment          = request.comment(),
    .transfers        = {*adjustment.value},
  });
}
