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
  const MoneyConfig& moneyConfig   = request.money_config();
  const ledger::IdempotencyKey key = ledger::operations::payments::getIdempotencyKey(request.transaction_id(), "deposit_released");
  const std::string transaction    = request.transaction_id().value();
  const Account holdAccount        = ledger::operations::getPlayerDepositHoldAccount(request.player_id(), moneyConfig, request.transaction_id());
  const Account debtAccount        = ledger::operations::getPlayerDebtAccount(request.player_id(), moneyConfig);
  const Account availableAccount   = ledger::operations::getPlayerAvailableAccount(request.player_id(), moneyConfig);
  return ledger::operations::getJournalEntrySpec(
    {
      .operation_id      = ledger::LedgerOperation::DepositReleased,
      .operation_version = ledger::chart::version1(),
      .reason_id         = ledger::UpdateBalanceReason::DepositReleased,
      .idempotency_key   = key,
      .links             = ledger::operations::payments::getLinks(request.transaction_id(), request.state_row_id(), request.provider_tx_id()),
      .reads             = {holdAccount, debtAccount, availableAccount},
      .planner_input     = ledger::operations::payments::getPlannerInput({request.player_id().toString(), transaction}),
      .close_after       = {holdAccount},
    },
    [holdAccount, debtAccount, availableAccount, transaction](const ledger::BalanceView& balances) noexcept
    {
      // Nothing held (0 or less) is no PositiveCents.
      const ledger::Result<ledger::PositiveCents> held = ledger::asResult(ledger::PositiveCents::create(balances.getBalance(holdAccount).value()));

      return held.value ? ledger::operations::payments::creditRepayingDebt(balances, holdAccount, debtAccount, availableAccount, *held.value)
                        : ledger::rejected("nothing held for " + transaction);
    });
}
