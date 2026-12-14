#include "ledger/core/AsCents.hpp"
#include "ledger/operations/Accounts.hpp"
#include "ledger/operations/JournalEntries.hpp"
#include "ledger/operations/MoneyConfigs.hpp"
#include "ledger/operations/Transfers.hpp"
#include "ledger/operations/chart/LedgerOperationVersions.hpp"
#include "ledger/operations/payments/PaymentClearing.hpp"
#include "ledger/operations/payments/PaymentKeys.hpp"
#include "ledger/operations/payments/PaymentLinks.hpp"
#include "ledger/operations/payments/PaymentsOperations.hpp"

#include <optional>
#include <vector>

namespace ledger::operations::withdrawal
{

Result<JournalEntrySpec> paid(const WithdrawalPaid& request) noexcept
{
  const MoneyConfig moneyConfig                = moneyConfigOf(request.funds());
  const std::optional<Funds>& feeToHouse       = request.fee_to_house();
  const std::optional<Funds>& tax              = request.tax();
  const std::optional<CountryCode>& taxCountry = request.tax_country();
  if (!inMoneyConfig(feeToHouse, moneyConfig) || !inMoneyConfig(tax, moneyConfig))
  {
    return Result<JournalEntrySpec>::fail("fee and tax must be in the withdrawal's money type and currency");
  }
  // Arithmetic on the amounts (an absent fee or tax is 0).
  const Cents amount = asCents(request.funds().amount());
  const Cents fee    = feeToHouse ? asCents(feeToHouse->amount()) : asCents(0);
  const Cents taxed  = tax ? asCents(tax->amount()) : asCents(0);
  // fee >= amount first, so amount - fee can't overflow; fee + tax could.
  if (fee < 0 || taxed < 0 || fee >= amount || taxed >= amount - fee)
  {
    return Result<JournalEntrySpec>::fail("fee and tax must be >= 0 and below the amount");
  }
  if (taxed > 0 && !taxCountry)
  {
    return Result<JournalEntrySpec>::fail("tax needs a country");
  }
  const IdempotencyKey key     = payments::idempotencyKey(request.transaction_id(), "withdrawal_paid");
  const Account pendingAccount = playerPendingWithdrawalAccount(request.player_id(), moneyConfig);
  const Result<TransferLine> paidOut =
    transfer(pendingAccount, payments::transactionClearingAccount(request.provider(), moneyConfig, request.transaction_id()), asCents(amount - fee - taxed));
  if (!paidOut.value)
  {
    return Result<JournalEntrySpec>::fail(paidOut.error);
  }
  // The fee and the tax only when there are some: a transfer moves something.
  std::vector<TransferLine> transfers{*paidOut.value};
  if (feeToHouse)
  {
    transfers.push_back(transfer(pendingAccount, houseFeeIncomeAccount(moneyConfig), feeToHouse->amount()));
  }
  if (tax && taxCountry)
  {
    transfers.push_back(transfer(pendingAccount, taxPayableAccount(*taxCountry, moneyConfig), tax->amount()));
  }
  return journalEntrySpec({
    .operation_id      = LedgerOperation::WithdrawalPaid,
    .operation_version = chart::version1(),
    .reason_id         = UpdateBalanceReason::WithdrawalApproveByPp,
    .idempotency_key   = key,
    .links             = payments::links(request.transaction_id(), request.state_row_id(), request.provider_tx_id()),
    .transfers         = transfers,
  });
}

} // namespace ledger::operations::withdrawal
