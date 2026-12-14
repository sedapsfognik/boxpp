#include "ledger/core/AsResult.hpp"
#include "ledger/core/Plans.hpp"
#include "ledger/operations/Accounts.hpp"
#include "ledger/operations/JournalEntries.hpp"
#include "ledger/operations/chart/LedgerOperationVersions.hpp"
#include "ledger/operations/payments/DebtRepayment.hpp"
#include "ledger/operations/payments/PaymentKeys.hpp"
#include "ledger/operations/payments/PaymentLinks.hpp"
#include "ledger/operations/payments/PaymentsOperations.hpp"
#include "ledger/operations/payments/PlannerInput.hpp"

#include <optional>
#include <string>

namespace ledger::operations::deposit
{

Result<JournalEntrySpec> released(const DepositReleased& request) noexcept
{
  const MoneyConfig& moneyConfig = request.money_config();
  const IdempotencyKey key       = payments::idempotencyKey(request.transaction_id(), "deposit_released");
  const std::string transaction  = request.transaction_id().value();
  const Account holdAccount      = playerDepositHoldAccount(request.player_id(), moneyConfig, request.transaction_id());
  const Account debtAccount      = playerDebtAccount(request.player_id(), moneyConfig);
  const Account availableAccount = playerAvailableAccount(request.player_id(), moneyConfig);
  return journalEntrySpec(
    {
      .operation_id      = LedgerOperation::DepositReleased,
      .operation_version = chart::version1(),
      .reason_id         = UpdateBalanceReason::DepositReleased,
      .idempotency_key   = key,
      .links             = payments::links(request.transaction_id(), request.state_row_id(), request.provider_tx_id()),
      .reads             = {holdAccount, debtAccount, availableAccount},
      .planner_input     = payments::plannerInput({request.player_id().toString(), transaction}),
      .close_after       = {holdAccount},
    },
    [holdAccount, debtAccount, availableAccount, transaction](const BalanceView& balances) noexcept
    {
      // Nothing held (0 or less) is no PositiveCents.
      const Result<PositiveCents> held = asResult(PositiveCents::create(balances.balance(holdAccount).value()));
      return held.value ? payments::creditRepayingDebt(balances, holdAccount, debtAccount, availableAccount, *held.value)
                        : rejected("nothing held for " + transaction);
    });
}

} // namespace ledger::operations::deposit
