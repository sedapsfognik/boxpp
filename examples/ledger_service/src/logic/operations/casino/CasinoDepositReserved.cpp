#include "logic/core/AsResult.hpp"
#include "logic/operations/Accounts.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/Links.hpp"
#include "logic/operations/MoneyConfigs.hpp"
#include "logic/operations/Transfers.hpp"
#include "logic/operations/casino/CasinoOperations.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"

namespace ledger::operations::casino
{

Result<JournalEntrySpec> depositReserved(const CasinoDepositReserved& request) noexcept
{
  const Result<IdempotencyKey> key = asResult(IdempotencyKey::create("casino-deposit:" + request.deposit_id().value() + ":reserve"));
  if (!key.value)
  {
    return Result<JournalEntrySpec>::fail(key.error);
  }

  const MoneyConfig moneyConfig    = moneyConfigOf(request.funds());
  const Account availableAccount   = playerAvailableAccount(request.player_id(), moneyConfig);
  const Account reservationAccount = playerBonusDepositAccount(request.player_id(), moneyConfig, request.deposit_id());
  return journalEntrySpec({
    .operation_id      = LedgerOperation::CasinoDepositReserved,
    .operation_version = chart::version1(),
    .reason_id         = UpdateBalanceReason::CasinoDepositReserved,
    .idempotency_key   = *key.value,
    .links             = {paymentTransactionLink(request.deposit_id())},
    .transfers         = {transfer(availableAccount, reservationAccount, request.funds().amount())},
  });
}

} // namespace ledger::operations::casino
