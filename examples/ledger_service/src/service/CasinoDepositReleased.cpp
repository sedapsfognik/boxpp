#include "logic/core/AsResult.hpp"
#include "logic/core/Plans.hpp"
#include "logic/operations/Accounts.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/Links.hpp"
#include "logic/operations/Transfers.hpp"
#include "logic/operations/casino/CasinoOperations.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::casinoDepositReleased(const CasinoDepositReleased& request) noexcept
{
  return getReceiptOfPosting(planCasinoDepositReleased(request));
}

ledger::Result<ledger::JournalEntrySpec> LedgerService::planCasinoDepositReleased(const CasinoDepositReleased& request) noexcept
{
  const ledger::Result<ledger::IdempotencyKey> key =
    ledger::asResult(ledger::IdempotencyKey::create("casino-deposit:" + request.depositId().value() + ":release"));

  if (!key.value)
  {
    return ledger::Result<ledger::JournalEntrySpec>::fail(key.error);
  }

  const MoneyConfig& moneyConfig   = request.moneyConfig();
  const Account reservationAccount = ledger::operations::getPlayerBonusDepositAccount(request.playerId(), moneyConfig, request.depositId());
  const Account availableAccount   = ledger::operations::getPlayerAvailableAccount(request.playerId(), moneyConfig);
  return ledger::operations::getJournalEntrySpec(
    {
      .operationId      = ledger::LedgerOperation::CasinoDepositReleased,
      .operationVersion = ledger::chart::version1(),
      .reasonId         = ledger::UpdateBalanceReason::CasinoDepositReleased,
      .idempotencyKey   = *key.value,
      .links            = {ledger::operations::getPaymentTransactionLink(request.depositId())},
      .reads            = {reservationAccount, availableAccount},
      .plannerInput     = "release",
      .closeAfter       = {reservationAccount},
    },
    [reservationAccount, availableAccount](const ledger::BalanceView& balances) noexcept
    {
      return balances.getStatus(reservationAccount) == ledger::AccountStatus::Open
               ? ledger::operations::moves({ledger::operations::transferIfAny(reservationAccount, availableAccount, balances.getBalance(reservationAccount))})
               : ledger::rejected("the deposit's reservation is already used by a bonus or released");
    });
}
