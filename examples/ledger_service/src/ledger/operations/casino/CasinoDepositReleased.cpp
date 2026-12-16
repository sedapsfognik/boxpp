#include "ledger/core/AsResult.hpp"
#include "ledger/core/Plans.hpp"
#include "ledger/operations/Accounts.hpp"
#include "ledger/operations/JournalEntries.hpp"
#include "ledger/operations/Links.hpp"
#include "ledger/operations/Transfers.hpp"
#include "ledger/operations/casino/CasinoOperations.hpp"
#include "ledger/operations/chart/LedgerOperationVersions.hpp"

namespace ledger::operations::casino
{

Result<JournalEntrySpec> depositReleased(const CasinoDepositReleased& request) noexcept
{
  const Result<IdempotencyKey> key = asResult(IdempotencyKey::create("casino-deposit:" + request.deposit_id().value() + ":release"));
  if (!key.value)
  {
    return Result<JournalEntrySpec>::fail(key.error);
  }

  const MoneyConfig& moneyConfig   = request.money_config();
  const Account reservationAccount = playerBonusDepositAccount(request.player_id(), moneyConfig, request.deposit_id());
  const Account availableAccount   = playerAvailableAccount(request.player_id(), moneyConfig);
  return journalEntrySpec(
    {
      .operation_id      = LedgerOperation::CasinoDepositReleased,
      .operation_version = chart::version1(),
      .reason_id         = UpdateBalanceReason::CasinoDepositReleased,
      .idempotency_key   = *key.value,
      .links             = {paymentTransactionLink(request.deposit_id())},
      .reads             = {reservationAccount, availableAccount},
      .planner_input     = "release",
      .close_after       = {reservationAccount},
    },
    [reservationAccount, availableAccount](const BalanceView& balances) noexcept
    {
      return balances.status(reservationAccount) == AccountStatus::Open
               ? moves({transferIfAny(reservationAccount, availableAccount, balances.balance(reservationAccount))})
               : rejected("the deposit's reservation is already used by a bonus or released");
    });
}

} // namespace ledger::operations::casino
