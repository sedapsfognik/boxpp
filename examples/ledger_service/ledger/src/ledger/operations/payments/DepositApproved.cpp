#include "ledger/operations/Accounts.hpp"
#include "ledger/operations/JournalEntries.hpp"
#include "ledger/operations/MoneyConfigs.hpp"
#include "ledger/operations/Transfers.hpp"
#include "ledger/operations/chart/LedgerOperationVersions.hpp"
#include "ledger/operations/payments/DebtRepayment.hpp"
#include "ledger/operations/payments/PaymentClearing.hpp"
#include "ledger/operations/payments/PaymentKeys.hpp"
#include "ledger/operations/payments/PaymentLinks.hpp"
#include "ledger/operations/payments/PaymentsOperations.hpp"
#include "ledger/operations/payments/PlannerInput.hpp"

#include <optional>
#include <string>
#include <vector>

namespace ledger::operations::deposit
{

Result<JournalEntrySpec> approved(const DepositApproved& request) noexcept
{
  const MoneyConfig moneyConfig                = moneyConfigOf(request.funds());
  const std::optional<Funds>& houseAbsorbedFee = request.house_absorbed_fee();
  if (!inMoneyConfig(houseAbsorbedFee, moneyConfig))
  {
    return Result<JournalEntrySpec>::fail("the absorbed fee must be in the deposit's money type and currency");
  }
  const IdempotencyKey key       = payments::idempotencyKey(request.transaction_id(), "deposit_approved");
  const PositiveCents amount     = request.funds().amount();
  const Account clearingAccount  = payments::transactionClearingAccount(request.provider(), moneyConfig, request.transaction_id());
  const Account debtAccount      = playerDebtAccount(request.player_id(), moneyConfig);
  const Account availableAccount = playerAvailableAccount(request.player_id(), moneyConfig);
  // The fee the house absorbs, when there is one: the house pays it to the provider.
  const Account pspFeeAccount = housePspFeeExpenseAccount(moneyConfig, request.provider());
  const std::vector<TransferLine> feeTransfers =
    houseAbsorbedFee ? std::vector<TransferLine>{transfer(pspFeeAccount, clearingAccount, houseAbsorbedFee->amount())} : std::vector<TransferLine>{};
  return journalEntrySpec(
    {
      .operation_id      = LedgerOperation::DepositApproved,
      .operation_version = chart::version1(),
      .reason_id         = UpdateBalanceReason::DepositApproveByPp,
      .idempotency_key   = key,
      .links             = payments::links(request.transaction_id(), request.state_row_id(), request.provider_tx_id()),
      .transfers         = feeTransfers,
      .reads             = {debtAccount, availableAccount, clearingAccount},
      .planner_input     = payments::plannerInput({request.player_id().toString(), ledger_api::toStringStd(request.provider()), amount.toString()}),
    },
    [clearingAccount, debtAccount, availableAccount, amount](const BalanceView& balances) noexcept
    {
      return payments::creditRepayingDebt(balances, clearingAccount, debtAccount, availableAccount, amount);
    });
}

} // namespace ledger::operations::deposit
