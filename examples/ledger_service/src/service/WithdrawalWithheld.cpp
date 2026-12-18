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
  const ledger::IdempotencyKey key = ledger::operations::payments::getIdempotencyKey(request.transaction_id(), "withdrawal_withheld");
  const Account pendingAccount     = ledger::operations::getPlayerPendingWithdrawalAccount(request.player_id(), moneyConfig);
  const Account withheldAccount    = ledger::operations::getPlayerWithheldAccount(request.player_id(), moneyConfig, request.transaction_id());
  return ledger::operations::getJournalEntrySpec({
    .operation_id      = ledger::LedgerOperation::WithdrawalWithheld,
    .operation_version = ledger::chart::version1(),
    .reason_id         = request.reason_id(),
    .idempotency_key   = key,
    .links             = ledger::operations::payments::getLinks(request.transaction_id(), request.state_row_id(), request.provider_tx_id()),
    .transfers         = {ledger::operations::transfer(pendingAccount, withheldAccount, request.funds().amount())},
  });
}
