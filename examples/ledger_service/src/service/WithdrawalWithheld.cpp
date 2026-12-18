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

Receipt LedgerService::getWithdrawalWithheld(const WithdrawalWithheld& request) noexcept
{
  return getReceiptOfPosting(planWithdrawalWithheld(request));
}

ledger::Result<ledger::JournalEntrySpec> LedgerService::planWithdrawalWithheld(const WithdrawalWithheld& request) noexcept
{
  const MoneyConfig moneyConfig    = ledger::operations::getMoneyConfig(request.funds());
  const ledger::IdempotencyKey key = ledger::operations::payments::getIdempotencyKey(request.transactionId(), "withdrawal_withheld");
  const Account pendingAccount     = ledger::operations::getPlayerPendingWithdrawalAccount(request.playerId(), moneyConfig);
  const Account withheldAccount    = ledger::operations::getPlayerWithheldAccount(request.playerId(), moneyConfig, request.transactionId());
  return ledger::operations::getJournalEntrySpec({
    .operationId      = ledger::LedgerOperation::WithdrawalWithheld,
    .operationVersion = ledger::chart::version1(),
    .reasonId         = request.reasonId(),
    .idempotencyKey   = key,
    .links            = ledger::operations::payments::getLinks(request.transactionId(), request.stateRowId(), request.providerTxId()),
    .transfers        = {ledger::operations::transfer(pendingAccount, withheldAccount, request.funds().amount())},
  });
}
