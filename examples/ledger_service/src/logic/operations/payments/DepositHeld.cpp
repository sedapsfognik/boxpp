#include "logic/operations/Accounts.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/MoneyConfigs.hpp"
#include "logic/operations/Transfers.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "logic/operations/payments/PaymentKeys.hpp"
#include "logic/operations/payments/PaymentLinks.hpp"
#include "logic/operations/payments/PaymentsOperations.hpp"

#include <optional>

namespace ledger::operations::deposit
{

Result<JournalEntrySpec> held(const DepositHeld& request) noexcept
{
  const MoneyConfig moneyConfig = moneyConfigOf(request.funds());
  const IdempotencyKey key      = payments::idempotencyKey(request.transaction_id(), "deposit_held");
  const Account clearingAccount = pspClearingAccount(request.provider(), moneyConfig, request.transaction_id());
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
