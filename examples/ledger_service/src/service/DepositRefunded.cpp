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
  const MoneyConfig& moneyConfig   = request.moneyConfig();
  const ledger::IdempotencyKey key = ledger::operations::payments::getIdempotencyKey(request.transactionId(), "deposit_refunded");
  const std::string transaction    = request.transactionId().value();
  const Account holdAccount        = ledger::operations::getPlayerDepositHoldAccount(request.playerId(), moneyConfig, request.transactionId());
  const Account clearingAccount    = ledger::operations::getPspClearingAccount(request.provider(), moneyConfig, request.transactionId());
  return ledger::operations::getJournalEntrySpec(
    {
      .operationId      = ledger::LedgerOperation::DepositRefunded,
      .operationVersion = ledger::chart::version1(),
      .reasonId         = request.reasonId(),
      .idempotencyKey   = key,
      .links            = ledger::operations::payments::getLinks(request.transactionId(), request.stateRowId(), request.providerTxId()),
      .reads            = {holdAccount, clearingAccount},
      .plannerInput = ledger::operations::payments::getPlannerInput({request.playerId().toString(), transaction, ledger_api::toStringStd(request.provider())}),
      .closeAfter   = {holdAccount},
    },
    [holdAccount, clearingAccount, transaction](const ledger::BalanceView& balances) noexcept
    {
      const ledger::Cents balance = balances.getBalance(holdAccount);

      return balance <= 0 ? ledger::rejected("nothing held for " + transaction)
                          : ledger::operations::moves({ledger::operations::transferIfAny(holdAccount, clearingAccount, balance)});
    });
}
