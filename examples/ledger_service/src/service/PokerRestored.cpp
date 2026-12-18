#include "logic/core/AsResult.hpp"
#include "logic/operations/Accounts.hpp"
#include "logic/operations/Links.hpp"
#include "logic/operations/poker/DrainAndClose.hpp"
#include "logic/operations/poker/PokerOperations.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::pokerRestored(const PokerRestored& request) noexcept
{
  return getReceiptOfPosting(planPokerRestored(request));
}

ledger::Result<ledger::JournalEntrySpec> LedgerService::planPokerRestored(const PokerRestored& request) noexcept
{
  const Account hangingAccount = request.kind() == ledger_api::HangingMoney::Table
                                   ? ledger::operations::getPlayerInPlayAccount(request.player_id(), request.money_config(), request.ref())
                                   : ledger::operations::getPlayerInWaitlistAccount(request.player_id(), request.money_config(), request.ref());

  const Account availableAccount = ledger::operations::getPlayerAvailableAccount(request.player_id(), request.money_config());

  // Once per restore run and account.
  const ledger::Result<ledger::IdempotencyKey> idempotencyKey =
    ledger::asResult(ledger::IdempotencyKey::create("restore:" + request.restore_run_id().value() + ":" + hangingAccount.digest()));

  if (!idempotencyKey.value)
  {
    return ledger::Result<ledger::JournalEntrySpec>::fail(idempotencyKey.error);
  }

  return ledger::operations::poker::drainAndClose(ledger::LedgerOperation::PokerRestored,
                                                  ledger::UpdateBalanceReason::MaintenanceRestore,
                                                  *idempotencyKey.value,
                                                  {ledger::operations::restoreRunLink(request.restore_run_id())},
                                                  hangingAccount,
                                                  availableAccount,
                                                  "hanging money");
}
