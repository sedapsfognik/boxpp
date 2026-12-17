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

Receipt LedgerService::withdrawalWithheld(const WithdrawalWithheld& request) noexcept
{
  return receiptOfPosting(planWithdrawalWithheld(request));
}

ledger::Result<ledger::JournalEntrySpec> LedgerService::planWithdrawalWithheld(const WithdrawalWithheld& request) noexcept
{
  const MoneyConfig moneyConfig    = ledger::operations::moneyConfigOf(request.funds());
  const ledger::IdempotencyKey key = ledger::operations::payments::idempotencyKey(request.transaction_id(), "withdrawal_withheld");
  const Account pendingAccount     = ledger::operations::playerPendingWithdrawalAccount(request.player_id(), moneyConfig);
  const Account withheldAccount    = ledger::operations::playerWithheldAccount(request.player_id(), moneyConfig, request.transaction_id());
  return ledger::operations::journalEntrySpec({
    .operation_id      = ledger::LedgerOperation::WithdrawalWithheld,
    .operation_version = ledger::chart::version1(),
    .reason_id         = request.reason_id(),
    .idempotency_key   = key,
    .links             = ledger::operations::payments::links(request.transaction_id(), request.state_row_id(), request.provider_tx_id()),
    .transfers         = {ledger::operations::transfer(pendingAccount, withheldAccount, request.funds().amount())},
  });
}
