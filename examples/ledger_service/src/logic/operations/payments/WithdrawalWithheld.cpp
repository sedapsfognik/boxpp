#include "logic/operations/Accounts.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/MoneyConfigs.hpp"
#include "logic/operations/Transfers.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "logic/operations/payments/PaymentKeys.hpp"
#include "logic/operations/payments/PaymentLinks.hpp"
#include "logic/operations/payments/PaymentsOperations.hpp"

#include <optional>

namespace ledger::operations::withdrawal
{

Result<JournalEntrySpec> withheld(const WithdrawalWithheld& request) noexcept
{
  const MoneyConfig moneyConfig = moneyConfigOf(request.funds());
  const IdempotencyKey key      = payments::idempotencyKey(request.transaction_id(), "withdrawal_withheld");
  const Account pendingAccount  = playerPendingWithdrawalAccount(request.player_id(), moneyConfig);
  const Account withheldAccount = playerWithheldAccount(request.player_id(), moneyConfig, request.transaction_id());
  return journalEntrySpec({
    .operation_id      = LedgerOperation::WithdrawalWithheld,
    .operation_version = chart::version1(),
    .reason_id         = request.reason_id(),
    .idempotency_key   = key,
    .links             = payments::links(request.transaction_id(), request.state_row_id(), request.provider_tx_id()),
    .transfers         = {transfer(pendingAccount, withheldAccount, request.funds().amount())},
  });
}

} // namespace ledger::operations::withdrawal
