#include "logic/operations/Accounts.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/MoneyConfigs.hpp"
#include "logic/operations/Transfers.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "logic/operations/payments/DebtRepayment.hpp"
#include "logic/operations/payments/PaymentKeys.hpp"
#include "logic/operations/payments/PaymentLinks.hpp"
#include "logic/operations/payments/PaymentsOperations.hpp"
#include "logic/operations/payments/PlannerInput.hpp"
#include "service/LedgerService.hpp"

#include <optional>
#include <string>
#include <vector>

Receipt LedgerService::depositApproved(const DepositApproved& request) noexcept
{
  return getReceiptOfPosting(planDepositApproved(request));
}

ledger::Result<ledger::JournalEntrySpec> LedgerService::planDepositApproved(const DepositApproved& request) noexcept
{
  const MoneyConfig moneyConfig                = ledger::operations::getMoneyConfig(request.funds());
  const std::optional<Funds>& houseAbsorbedFee = request.house_absorbed_fee();
  if (!ledger::operations::inMoneyConfig(houseAbsorbedFee, moneyConfig))
  {
    return ledger::Result<ledger::JournalEntrySpec>::fail("the absorbed fee must be in the deposit's money type and currency");
  }

  const ledger::IdempotencyKey key   = ledger::operations::payments::getIdempotencyKey(request.transaction_id(), "deposit_approved");
  const ledger::PositiveCents amount = request.funds().amount();
  const Account clearingAccount      = ledger::operations::getPspClearingAccount(request.provider(), moneyConfig, request.transaction_id());
  const Account debtAccount          = ledger::operations::getPlayerDebtAccount(request.player_id(), moneyConfig);
  const Account availableAccount     = ledger::operations::getPlayerAvailableAccount(request.player_id(), moneyConfig);
  // The fee the house absorbs, when there is one: the house pays it to the provider.
  const Account pspFeeAccount = ledger::operations::getHousePspFeeExpenseAccount(moneyConfig, request.provider(), request.transaction_id());

  const std::vector<TransferLine> feeTransfers =
    houseAbsorbedFee ? std::vector<TransferLine>{ledger::operations::transfer(pspFeeAccount, clearingAccount, houseAbsorbedFee->amount())}
                     : std::vector<TransferLine>{};

  return ledger::operations::getJournalEntrySpec(
    {
      .operation_id      = ledger::LedgerOperation::DepositApproved,
      .operation_version = ledger::chart::version1(),
      .reason_id         = ledger::UpdateBalanceReason::DepositApproveByPp,
      .idempotency_key   = key,
      .links             = ledger::operations::payments::getLinks(request.transaction_id(), request.state_row_id(), request.provider_tx_id()),
      .transfers         = feeTransfers,
      .reads             = {debtAccount, availableAccount, clearingAccount},
      .planner_input =
        ledger::operations::payments::getPlannerInput({request.player_id().toString(), ledger_api::toStringStd(request.provider()), amount.toString()}),
    },
    [clearingAccount, debtAccount, availableAccount, amount](const ledger::BalanceView& balances) noexcept
    {
      return ledger::operations::payments::creditRepayingDebt(balances, clearingAccount, debtAccount, availableAccount, amount);
    });
}
