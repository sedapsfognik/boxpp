#include "logic/core/Plans.hpp"
#include "logic/operations/Accounts.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/Transfers.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "logic/operations/payments/PaymentKeys.hpp"
#include "logic/operations/payments/PaymentLinks.hpp"
#include "logic/operations/payments/PaymentsOperations.hpp"
#include "logic/operations/payments/PlannerInput.hpp"
#include "service/LedgerService.hpp"

#include <optional>
#include <string>

Receipt LedgerService::depositRefunded(const DepositRefunded& request) noexcept
{
  return getReceiptOfPosting(planDepositRefunded(request));
}

ledger::Result<ledger::JournalEntrySpec> LedgerService::planDepositRefunded(const DepositRefunded& request) noexcept
{
  const MoneyConfig& moneyConfig   = request.money_config();
  const ledger::IdempotencyKey key = ledger::operations::payments::getIdempotencyKey(request.transaction_id(), "deposit_refunded");
  const std::string transaction    = request.transaction_id().value();
  const Account holdAccount        = ledger::operations::getPlayerDepositHoldAccount(request.player_id(), moneyConfig, request.transaction_id());
  const Account clearingAccount    = ledger::operations::getPspClearingAccount(request.provider(), moneyConfig, request.transaction_id());
  return ledger::operations::getJournalEntrySpec(
    {
      .operation_id      = ledger::LedgerOperation::DepositRefunded,
      .operation_version = ledger::chart::version1(),
      .reason_id         = request.reason_id(),
      .idempotency_key   = key,
      .links             = ledger::operations::payments::getLinks(request.transaction_id(), request.state_row_id(), request.provider_tx_id()),
      .reads             = {holdAccount, clearingAccount},
      .planner_input =
        ledger::operations::payments::getPlannerInput({request.player_id().toString(), transaction, ledger_api::toStringStd(request.provider())}),
      .close_after = {holdAccount},
    },
    [holdAccount, clearingAccount, transaction](const ledger::BalanceView& balances) noexcept
    {
      const ledger::Cents balance = balances.getBalance(holdAccount);

      return balance <= 0 ? ledger::rejected("nothing held for " + transaction)
                          : ledger::operations::moves({ledger::operations::transferIfAny(holdAccount, clearingAccount, balance)});
    });
}
