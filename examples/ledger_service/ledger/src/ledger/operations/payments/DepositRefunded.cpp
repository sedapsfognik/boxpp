#include "ledger/core/Plans.hpp"
#include "ledger/operations/Accounts.hpp"
#include "ledger/operations/JournalEntries.hpp"
#include "ledger/operations/Transfers.hpp"
#include "ledger/operations/chart/LedgerOperationVersions.hpp"
#include "ledger/operations/payments/PaymentClearing.hpp"
#include "ledger/operations/payments/PaymentKeys.hpp"
#include "ledger/operations/payments/PaymentLinks.hpp"
#include "ledger/operations/payments/PaymentsOperations.hpp"
#include "ledger/operations/payments/PlannerInput.hpp"

#include <optional>
#include <string>

namespace ledger::operations::deposit
{

Result<JournalEntrySpec> refunded(const DepositRefunded& request) noexcept
{
  const MoneyConfig& moneyConfig = request.money_config();
  const IdempotencyKey key       = payments::idempotencyKey(request.transaction_id(), "deposit_refunded");
  const std::string transaction  = request.transaction_id().value();
  const Account holdAccount      = playerDepositHoldAccount(request.player_id(), moneyConfig, request.transaction_id());
  const Account clearingAccount  = payments::transactionClearingAccount(request.provider(), moneyConfig, request.transaction_id());
  return journalEntrySpec(
    {
      .operation_id      = LedgerOperation::DepositRefunded,
      .operation_version = chart::version1(),
      .reason_id         = request.reason_id(),
      .idempotency_key   = key,
      .links             = payments::links(request.transaction_id(), request.state_row_id(), request.provider_tx_id()),
      .reads             = {holdAccount, clearingAccount},
      .planner_input     = payments::plannerInput({request.player_id().toString(), transaction, ledger_api::toStringStd(request.provider())}),
      .close_after       = {holdAccount},
    },
    [holdAccount, clearingAccount, transaction](const BalanceView& balances) noexcept
    {
      const Cents held = balances.balance(holdAccount);
      return held <= 0 ? rejected("nothing held for " + transaction) : moves({transferIfAny(holdAccount, clearingAccount, held)});
    });
}

} // namespace ledger::operations::deposit
