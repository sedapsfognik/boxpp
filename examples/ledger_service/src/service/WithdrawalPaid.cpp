#include "logic/core/AsCents.hpp"
#include "logic/operations/Accounts.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/MoneyConfigs.hpp"
#include "logic/operations/Transfers.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "logic/operations/payments/PaymentKeys.hpp"
#include "logic/operations/payments/PaymentLinks.hpp"
#include "logic/operations/payments/PaymentsOperations.hpp"
#include "service/LedgerService.hpp"

#include <optional>
#include <vector>

Receipt LedgerService::withdrawalPaid(const WithdrawalPaid& request) noexcept
{
  return getReceiptOfPosting(planWithdrawalPaid(request));
}

ledger::Result<ledger::JournalEntrySpec> LedgerService::planWithdrawalPaid(const WithdrawalPaid& request) noexcept
{
  const MoneyConfig moneyConfig                        = ledger::operations::getMoneyConfig(request.funds());
  const std::optional<Funds>& feeToHouse               = request.feeToHouse();
  const std::optional<Funds>& tax                      = request.tax();
  const std::optional<ledger::CountryCode>& taxCountry = request.taxCountry();
  if (!ledger::operations::inMoneyConfig(feeToHouse, moneyConfig) || !ledger::operations::inMoneyConfig(tax, moneyConfig))
  {
    return ledger::Result<ledger::JournalEntrySpec>::fail("fee and tax must be in the withdrawal's money type and currency");
  }

  // Arithmetic on the amounts (an absent fee or tax is 0).
  const ledger::Cents amount = ledger::asCents(request.funds().amount());
  const ledger::Cents fee    = feeToHouse ? ledger::asCents(feeToHouse->amount()) : ledger::asCents(0);
  const ledger::Cents taxed  = tax ? ledger::asCents(tax->amount()) : ledger::asCents(0);
  // fee >= amount first, so amount - fee can't overflow; fee + tax could.
  if (fee < 0 || taxed < 0 || fee >= amount || taxed >= amount - fee)
  {
    return ledger::Result<ledger::JournalEntrySpec>::fail("fee and tax must be >= 0 and below the amount");
  }

  if (taxed > 0 && !taxCountry)
  {
    return ledger::Result<ledger::JournalEntrySpec>::fail("tax needs a country");
  }

  const ledger::IdempotencyKey key = ledger::operations::payments::getIdempotencyKey(request.transactionId(), "withdrawal_paid");
  const Account pendingAccount     = ledger::operations::getPlayerPendingWithdrawalAccount(request.playerId(), moneyConfig);

  const ledger::Result<TransferLine> paidOut = ledger::operations::transfer(
    pendingAccount, ledger::operations::getPspClearingAccount(request.provider(), moneyConfig, request.transactionId()), ledger::asCents(amount - fee - taxed));

  if (!paidOut.value)
  {
    return ledger::Result<ledger::JournalEntrySpec>::fail(paidOut.error);
  }

  // The fee and the tax only when there are some: a transfer moves something.
  std::vector<TransferLine> transfers{*paidOut.value};
  if (feeToHouse)
  {
    transfers.push_back(
      ledger::operations::transfer(pendingAccount, ledger::operations::getHouseFeeIncomeAccount(moneyConfig, request.playerId()), feeToHouse->amount()));
  }

  if (tax && taxCountry)
  {
    transfers.push_back(
      ledger::operations::transfer(pendingAccount, ledger::operations::getTaxPayableAccount(*taxCountry, moneyConfig, request.playerId()), tax->amount()));
  }

  return ledger::operations::getJournalEntrySpec({
    .operationId      = ledger::LedgerOperation::WithdrawalPaid,
    .operationVersion = ledger::chart::version1(),
    .reasonId         = ledger::UpdateBalanceReason::WithdrawalApproveByPp,
    .idempotencyKey   = key,
    .links            = ledger::operations::payments::getLinks(request.transactionId(), request.stateRowId(), request.providerTxId()),
    .transfers        = transfers,
  });
}
