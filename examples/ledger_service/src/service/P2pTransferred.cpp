#include "logic/operations/Accounts.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/MoneyConfigs.hpp"
#include "logic/operations/Transfers.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "logic/operations/other/OtherOperations.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::p2pTransferred(const P2pTransferred& request) noexcept
{
  return receiptOfPosting(planP2pTransferred(request));
}

ledger::Result<ledger::JournalEntrySpec> LedgerService::planP2pTransferred(const P2pTransferred& request) noexcept
{
  const MoneyConfig moneyConfig = ledger::operations::moneyConfigOf(request.funds());
  const Account senderAccount   = ledger::operations::playerAvailableAccount(request.from_player_id(), moneyConfig);
  const Account receiverAccount = ledger::operations::playerAvailableAccount(request.to_player_id(), moneyConfig);
  return ledger::operations::journalEntrySpec({
    .operation_id      = ledger::LedgerOperation::P2pTransferred,
    .operation_version = ledger::chart::version1(),
    .reason_id         = ledger::UpdateBalanceReason::TransferMoneyP2P,
    .idempotency_key   = request.idempotency_key(),
    .transfers         = {ledger::operations::transfer(senderAccount, receiverAccount, request.funds().amount())},
  });
}
