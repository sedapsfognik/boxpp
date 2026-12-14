#include "ledger/core/AsResult.hpp"
#include "ledger/core/StableText.hpp"
#include "ledger/templates/Accounts.hpp"
#include "ledger/templates/Links.hpp"
#include "ledger/templates/poker/DrainAndClose.hpp"
#include "ledger/templates/poker/PokerTemplates.hpp"

namespace ledger::templates::poker
{

Result<JournalEntrySpec> restored(const PokerRestored& request) noexcept
{
  const Account hangingAccount   = request.kind() == ledger_api::HangingMoney::Table
                                     ? playerInPlayAccount(request.player_id(), request.money_config(), request.ref())
                                     : playerInWaitlistAccount(request.player_id(), request.money_config(), request.ref());
  const Account availableAccount = playerAvailableAccount(request.player_id(), request.money_config());
  // Once per restore run and account.
  const Result<IdempotencyKey> idempotencyKey =
    asResult(IdempotencyKey::create("restore:" + request.restore_run_id().value() + ":" + stableText(hangingAccount)));
  if (!idempotencyKey.value)
  {
    return Result<JournalEntrySpec>::fail(idempotencyKey.error);
  }
  return drainAndClose(JournalTemplate::PokerRestored,
                       UpdateBalanceReason::MaintenanceRestore,
                       *idempotencyKey.value,
                       {restoreRunLink(request.restore_run_id())},
                       hangingAccount,
                       availableAccount,
                       "hanging money");
}

} // namespace ledger::templates::poker
