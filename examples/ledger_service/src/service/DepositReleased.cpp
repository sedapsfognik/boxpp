#include "logic/core/AsResult.hpp"
#include "logic/core/Plans.hpp"
#include "logic/operations/Accounts.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "logic/operations/payments/DebtRepayment.hpp"
#include "logic/operations/payments/PaymentKeys.hpp"
#include "logic/operations/payments/PaymentLinks.hpp"
#include "logic/operations/payments/PaymentsOperations.hpp"
#include "logic/operations/payments/PlannerInput.hpp"
#include "service/LedgerService.hpp"

#include <optional>
#include <string>

Receipt LedgerService::depositReleased(const DepositReleased& request) noexcept
{
  return getReceiptOfPosting(planDepositReleased(request));
}

ledger::Result<ledger::JournalEntrySpec> LedgerService::planDepositReleased(const DepositReleased& request) noexcept
{
  const MoneyConfig& moneyConfig   = request.moneyConfig();
  const ledger::IdempotencyKey key = ledger::operations::payments::getIdempotencyKey(request.transactionId(), "deposit_released");
  const std::string transaction    = request.transactionId().value();
  const Account holdAccount        = ledger::operations::getPlayerDepositHoldAccount(request.playerId(), moneyConfig, request.transactionId());
  const Account debtAccount        = ledger::operations::getPlayerDebtAccount(request.playerId(), moneyConfig);
  const Account availableAccount   = ledger::operations::getPlayerAvailableAccount(request.playerId(), moneyConfig);
  return ledger::operations::getJournalEntrySpec(
    {
      .operationId      = ledger::LedgerOperation::DepositReleased,
      .operationVersion = ledger::chart::version1(),
      .reasonId         = ledger::UpdateBalanceReason::DepositReleased,
      .idempotencyKey   = key,
      .links            = ledger::operations::payments::getLinks(request.transactionId(), request.stateRowId(), request.providerTxId()),
      .reads            = {holdAccount, debtAccount, availableAccount},
      .plannerInput     = ledger::operations::payments::getPlannerInput({request.playerId().toString(), transaction}),
      .closeAfter       = {holdAccount},
    },
    [holdAccount, debtAccount, availableAccount, transaction](const ledger::BalanceView& balances) noexcept
    {
      // Nothing held (0 or less) is no PositiveCents.
      const ledger::Result<ledger::PositiveCents> held = ledger::asResult(ledger::PositiveCents::create(balances.getBalance(holdAccount).value()));

      return held.value ? ledger::operations::payments::creditRepayingDebt(balances, holdAccount, debtAccount, availableAccount, *held.value)
                        : ledger::rejected("nothing held for " + transaction);
    });
}
