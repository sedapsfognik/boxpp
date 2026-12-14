#include "ledger/core/AsCents.hpp"
#include "ledger/core/ExpectValid.hpp"
#include "ledger/operations/Accounts.hpp"
#include "ledger/operations/JournalEntries.hpp"
#include "ledger/operations/MoneyConfigs.hpp"
#include "ledger/operations/Transfers.hpp"
#include "ledger/operations/chart/LedgerOperationVersions.hpp"
#include "ledger/operations/payments/PaymentClearing.hpp"
#include "ledger/operations/payments/PaymentLinks.hpp"
#include "ledger/operations/payments/PaymentsOperations.hpp"
#include "ledger/operations/payments/PlannerInput.hpp"

#include <algorithm>
#include <optional>
#include <string>

namespace ledger::operations::deposit
{

Result<JournalEntrySpec> chargedBack(const DepositChargedBack& request) noexcept
{
  const MoneyConfig moneyConfig = moneyConfigOf(request.funds());
  // A uuid (36), ":chargeback:" (12) and a ExternalRefId (at most 64) always fit an IdempotencyKey (128).
  const IdempotencyKey key =
    expectValid(IdempotencyKey::create(request.transaction_id().value() + ":chargeback:" + request.provider_status().value()), "chargeback idempotency key");
  const PositiveCents amount     = request.funds().amount();
  const Account availableAccount = playerAvailableAccount(request.player_id(), moneyConfig);
  const Account debtAccount      = playerDebtAccount(request.player_id(), moneyConfig);
  const Account clearingAccount  = payments::transactionClearingAccount(request.provider(), moneyConfig, request.transaction_id());
  return journalEntrySpec(
    {
      .operation_id      = LedgerOperation::DepositChargedBack,
      .operation_version = chart::version1(),
      .reason_id         = UpdateBalanceReason::DepositChargedBack,
      .idempotency_key   = key,
      .links             = payments::links(request.transaction_id(), request.state_row_id(), request.provider_tx_id()),
      .reads             = {availableAccount, debtAccount, clearingAccount},
      .planner_input     = payments::plannerInput({request.player_id().toString(), ledger_api::toStringStd(request.provider()), amount.toString()}),
    },
    [amount, availableAccount, debtAccount, clearingAccount](const BalanceView& balances) noexcept
    {
      const Cents fromAvailable = std::min(asCents(amount), std::max(asCents(0), balances.balance(availableAccount)));
      return moves(
        {transferIfAny(availableAccount, clearingAccount, fromAvailable), transferIfAny(debtAccount, clearingAccount, asCents(amount - fromAvailable))});
    });
}

} // namespace ledger::operations::deposit
