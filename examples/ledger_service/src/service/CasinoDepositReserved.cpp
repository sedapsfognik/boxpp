#include "logic/core/AsResult.hpp"
#include "logic/operations/Accounts.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/Links.hpp"
#include "logic/operations/MoneyConfigs.hpp"
#include "logic/operations/Transfers.hpp"
#include "logic/operations/casino/CasinoOperations.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::casinoDepositReserved(const CasinoDepositReserved& request) noexcept
{
  return getReceiptOfPosting(planCasinoDepositReserved(request));
}

ledger::Result<ledger::JournalEntrySpec> LedgerService::planCasinoDepositReserved(const CasinoDepositReserved& request) noexcept
{
  const ledger::Result<ledger::IdempotencyKey> key =
    ledger::asResult(ledger::IdempotencyKey::create("casino-deposit:" + request.deposit_id().value() + ":reserve"));

  if (!key.value)
  {
    return ledger::Result<ledger::JournalEntrySpec>::fail(key.error);
  }

  const MoneyConfig moneyConfig    = ledger::operations::getMoneyConfig(request.funds());
  const Account availableAccount   = ledger::operations::getPlayerAvailableAccount(request.player_id(), moneyConfig);
  const Account reservationAccount = ledger::operations::getPlayerBonusDepositAccount(request.player_id(), moneyConfig, request.deposit_id());
  return ledger::operations::getJournalEntrySpec({
    .operation_id      = ledger::LedgerOperation::CasinoDepositReserved,
    .operation_version = ledger::chart::version1(),
    .reason_id         = ledger::UpdateBalanceReason::CasinoDepositReserved,
    .idempotency_key   = *key.value,
    .links             = {ledger::operations::getPaymentTransactionLink(request.deposit_id())},
    .transfers         = {ledger::operations::transfer(availableAccount, reservationAccount, request.funds().amount())},
  });
}
