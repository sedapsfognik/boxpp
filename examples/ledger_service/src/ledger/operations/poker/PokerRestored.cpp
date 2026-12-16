#include "ledger/core/AsResult.hpp"
#include "ledger/core/JsonText.hpp"
#include "ledger/operations/Accounts.hpp"
#include "ledger/operations/Links.hpp"
#include "ledger/operations/poker/DrainAndClose.hpp"
#include "ledger/operations/poker/PokerOperations.hpp"

namespace ledger::operations::poker
{

Result<JournalEntrySpec> restored(const PokerRestored& request) noexcept
{
  const Account hangingAccount   = request.kind() == ledger_api::HangingMoney::Table
                                     ? playerInPlayAccount(request.player_id(), request.money_config(), request.ref())
                                     : playerInWaitlistAccount(request.player_id(), request.money_config(), request.ref());
  const Account availableAccount = playerAvailableAccount(request.player_id(), request.money_config());
  // Once per restore run and account.
  const Result<IdempotencyKey> idempotencyKey = asResult(IdempotencyKey::create("restore:" + request.restore_run_id().value() + ":" + hangingAccount.digest()));
  if (!idempotencyKey.value)
  {
    return Result<JournalEntrySpec>::fail(idempotencyKey.error);
  }

  return drainAndClose(LedgerOperation::PokerRestored,
                       UpdateBalanceReason::MaintenanceRestore,
                       *idempotencyKey.value,
                       {restoreRunLink(request.restore_run_id())},
                       hangingAccount,
                       availableAccount,
                       "hanging money");
}

} // namespace ledger::operations::poker
