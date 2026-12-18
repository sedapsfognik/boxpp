#include "logic/core/AsCents.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/operations/Accounts.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/MoneyConfigs.hpp"
#include "logic/operations/Transfers.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "logic/operations/payments/PaymentLinks.hpp"
#include "logic/operations/payments/PaymentsOperations.hpp"
#include "logic/operations/payments/PlannerInput.hpp"
#include "service/LedgerService.hpp"

#include <algorithm>
#include <optional>
#include <string>

Receipt LedgerService::depositChargedBack(const DepositChargedBack& request) noexcept
{
  return getReceiptOfPosting(planDepositChargedBack(request));
}

ledger::Result<ledger::JournalEntrySpec> LedgerService::planDepositChargedBack(const DepositChargedBack& request) noexcept
{
  const MoneyConfig moneyConfig = ledger::operations::getMoneyConfig(request.funds());

  // A uuid (36), ":chargeback:" (12) and a ExternalRefId (at most 64) always fit an IdempotencyKey (128).
  const ledger::IdempotencyKey key = ledger::expectValid(
    ledger::IdempotencyKey::create(request.transaction_id().value() + ":chargeback:" + request.provider_status().value()), "chargeback idempotency key");

  const ledger::PositiveCents amount = request.funds().amount();
  const Account availableAccount     = ledger::operations::getPlayerAvailableAccount(request.player_id(), moneyConfig);
  const Account debtAccount          = ledger::operations::getPlayerDebtAccount(request.player_id(), moneyConfig);
  const Account clearingAccount      = ledger::operations::getPspClearingAccount(request.provider(), moneyConfig, request.transaction_id());
  return ledger::operations::getJournalEntrySpec(
    {
      .operation_id      = ledger::LedgerOperation::DepositChargedBack,
      .operation_version = ledger::chart::version1(),
      .reason_id         = ledger::UpdateBalanceReason::DepositChargedBack,
      .idempotency_key   = key,
      .links             = ledger::operations::payments::getLinks(request.transaction_id(), request.state_row_id(), request.provider_tx_id()),
      .reads             = {availableAccount, debtAccount, clearingAccount},
      .planner_input =
        ledger::operations::payments::getPlannerInput({request.player_id().toString(), ledger_api::toStringStd(request.provider()), amount.toString()}),
    },
    [amount, availableAccount, debtAccount, clearingAccount](const ledger::BalanceView& balances) noexcept
    {
      const ledger::Cents fromAvailable = std::min(ledger::asCents(amount), std::max(ledger::asCents(0), balances.getBalance(availableAccount)));

      return ledger::operations::moves({ledger::operations::transferIfAny(availableAccount, clearingAccount, fromAvailable),
                                        ledger::operations::transferIfAny(debtAccount, clearingAccount, ledger::asCents(amount - fromAvailable))});
    });
}
