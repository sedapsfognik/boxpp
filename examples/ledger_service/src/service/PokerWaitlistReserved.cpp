#include "logic/operations/Accounts.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/MoneyConfigs.hpp"
#include "logic/operations/Transfers.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "logic/operations/poker/PokerOperations.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::pokerWaitlistReserved(const PokerWaitlistReserved& request) noexcept
{
  return getReceiptOfPosting(planPokerWaitlistReserved(request));
}

ledger::Result<ledger::JournalEntrySpec> LedgerService::planPokerWaitlistReserved(const PokerWaitlistReserved& request) noexcept
{
  const MoneyConfig moneyConfig  = ledger::operations::getMoneyConfig(request.funds());
  const Account availableAccount = ledger::operations::getPlayerAvailableAccount(request.playerId(), moneyConfig);
  const Account waitlistAccount  = ledger::operations::getPlayerInWaitlistAccount(request.playerId(), moneyConfig, request.waitlistEntryId());
  return ledger::operations::getJournalEntrySpec({
    .operationId      = ledger::LedgerOperation::PokerWaitlistReserved,
    .operationVersion = ledger::chart::version1(),
    .reasonId         = ledger::UpdateBalanceReason::WaitlistReserve,
    .idempotencyKey   = request.idempotencyKey(),
    .transfers        = {ledger::operations::transfer(availableAccount, waitlistAccount, request.funds().amount())},
  });
}
