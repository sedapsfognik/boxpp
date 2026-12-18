#include "logic/operations/Accounts.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/MoneyConfigs.hpp"
#include "logic/operations/Transfers.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "logic/operations/other/OtherOperations.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::p2pTransferred(const P2pTransferred& request) noexcept
{
  return getReceiptOfPosting(planP2pTransferred(request));
}

ledger::Result<ledger::JournalEntrySpec> LedgerService::planP2pTransferred(const P2pTransferred& request) noexcept
{
  const MoneyConfig moneyConfig = ledger::operations::getMoneyConfig(request.funds());
  const Account senderAccount   = ledger::operations::getPlayerAvailableAccount(request.fromPlayerId(), moneyConfig);
  const Account receiverAccount = ledger::operations::getPlayerAvailableAccount(request.toPlayerId(), moneyConfig);
  return ledger::operations::getJournalEntrySpec({
    .operationId      = ledger::LedgerOperation::P2pTransferred,
    .operationVersion = ledger::chart::version1(),
    .reasonId         = ledger::UpdateBalanceReason::TransferMoneyP2P,
    .idempotencyKey   = request.idempotencyKey(),
    .transfers        = {ledger::operations::transfer(senderAccount, receiverAccount, request.funds().amount())},
  });
}
