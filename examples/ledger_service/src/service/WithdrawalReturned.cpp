#include "logic/operations/Accounts.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/MoneyConfigs.hpp"
#include "logic/operations/Transfers.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "logic/operations/payments/PaymentKeys.hpp"
#include "logic/operations/payments/PaymentLinks.hpp"
#include "logic/operations/payments/PaymentsOperations.hpp"
#include "service/LedgerService.hpp"

#include <optional>

Receipt LedgerService::withdrawalReturned(const WithdrawalReturned& request) noexcept
{
  return getReceiptOfPosting(planWithdrawalReturned(request));
}

ledger::Result<ledger::JournalEntrySpec> LedgerService::planWithdrawalReturned(const WithdrawalReturned& request) noexcept
{
  const MoneyConfig moneyConfig    = ledger::operations::getMoneyConfig(request.funds());
  const ledger::IdempotencyKey key = ledger::operations::payments::getIdempotencyKey(request.transactionId(), "withdrawal_returned");
  const Account pendingAccount     = ledger::operations::getPlayerPendingWithdrawalAccount(request.playerId(), moneyConfig);
  const Account availableAccount   = ledger::operations::getPlayerAvailableAccount(request.playerId(), moneyConfig);
  return ledger::operations::getJournalEntrySpec({
    .operationId      = ledger::LedgerOperation::WithdrawalReturned,
    .operationVersion = ledger::chart::version1(),
    .reasonId         = request.reasonId(),
    .idempotencyKey   = key,
    .links            = ledger::operations::payments::getLinks(request.transactionId(), request.stateRowId(), request.providerTxId()),
    .transfers        = {ledger::operations::transfer(pendingAccount, availableAccount, request.funds().amount())},
  });
}
