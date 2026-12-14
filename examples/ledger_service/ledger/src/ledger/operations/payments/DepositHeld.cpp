#include "ledger/operations/Accounts.hpp"
#include "ledger/operations/JournalEntries.hpp"
#include "ledger/operations/MoneyConfigs.hpp"
#include "ledger/operations/Transfers.hpp"
#include "ledger/operations/chart/LedgerOperationVersions.hpp"
#include "ledger/operations/payments/PaymentClearing.hpp"
#include "ledger/operations/payments/PaymentKeys.hpp"
#include "ledger/operations/payments/PaymentLinks.hpp"
#include "ledger/operations/payments/PaymentsOperations.hpp"

#include <optional>

namespace ledger::operations::deposit
{

Result<JournalEntrySpec> held(const DepositHeld& request) noexcept
{
  const MoneyConfig moneyConfig = moneyConfigOf(request.funds());
  const IdempotencyKey key      = payments::idempotencyKey(request.transaction_id(), "deposit_held");
  const Account clearingAccount = payments::transactionClearingAccount(request.provider(), moneyConfig, request.transaction_id());
  const Account holdAccount     = playerDepositHoldAccount(request.player_id(), moneyConfig, request.transaction_id());
  return journalEntrySpec({
    .operation_id      = LedgerOperation::DepositHeld,
    .operation_version = chart::version1(),
    .reason_id         = UpdateBalanceReason::DepositHeld,
    .idempotency_key   = key,
    .links             = payments::links(request.transaction_id(), request.state_row_id(), request.provider_tx_id()),
    .transfers         = {transfer(clearingAccount, holdAccount, request.funds().amount())},
  });
}

} // namespace ledger::operations::deposit
