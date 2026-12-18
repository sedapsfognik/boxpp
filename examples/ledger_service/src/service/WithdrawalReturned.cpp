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
  const ledger::IdempotencyKey key = ledger::operations::payments::getIdempotencyKey(request.transaction_id(), "withdrawal_returned");
  const Account pendingAccount     = ledger::operations::getPlayerPendingWithdrawalAccount(request.player_id(), moneyConfig);
  const Account availableAccount   = ledger::operations::getPlayerAvailableAccount(request.player_id(), moneyConfig);
  return ledger::operations::getJournalEntrySpec({
    .operation_id      = ledger::LedgerOperation::WithdrawalReturned,
    .operation_version = ledger::chart::version1(),
    .reason_id         = request.reason_id(),
    .idempotency_key   = key,
    .links             = ledger::operations::payments::getLinks(request.transaction_id(), request.state_row_id(), request.provider_tx_id()),
    .transfers         = {ledger::operations::transfer(pendingAccount, availableAccount, request.funds().amount())},
  });
}
