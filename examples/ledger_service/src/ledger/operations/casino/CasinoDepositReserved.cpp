#include "ledger/core/AsResult.hpp"
#include "ledger/operations/Accounts.hpp"
#include "ledger/operations/JournalEntries.hpp"
#include "ledger/operations/Links.hpp"
#include "ledger/operations/MoneyConfigs.hpp"
#include "ledger/operations/Transfers.hpp"
#include "ledger/operations/casino/CasinoOperations.hpp"
#include "ledger/operations/chart/LedgerOperationVersions.hpp"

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
