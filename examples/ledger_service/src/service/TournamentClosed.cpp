#include "logic/core/AsResult.hpp"
#include "logic/core/Plans.hpp"
#include "logic/operations/Accounts.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/Links.hpp"
#include "logic/operations/Transfers.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "logic/operations/other/OtherOperations.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::tournamentClosed(const TournamentClosed& request) noexcept
{
  return getReceiptOfPosting(planTournamentClosed(request));
}

ledger::Result<ledger::JournalEntrySpec> LedgerService::planTournamentClosed(const TournamentClosed& request) noexcept
{
  const ledger::Result<ledger::IdempotencyKey> key =
    ledger::asResult(ledger::IdempotencyKey::create("tournament:" + request.tournament_id().value() + ":close"));

  if (!key.value)
  {
    return ledger::Result<ledger::JournalEntrySpec>::fail(key.error);
  }

  const Account poolAccount       = ledger::operations::getTournamentPoolAccount(request.tournament_id(), request.money_config());
  const Account feeIncomeAccount  = ledger::operations::getHouseFeeIncomeAccount(request.money_config(), request.tournament_id());
  const Account chipIssuerAccount = ledger::operations::getTournamentChipIssuerAccount(request.tournament_id(), request.chip_config());
  return ledger::operations::getJournalEntrySpec(
    {
      .operation_id      = ledger::LedgerOperation::TournamentClosed,
      .operation_version = ledger::chart::version1(),
      .reason_id         = ledger::UpdateBalanceReason::TournamentClosed,
      .idempotency_key   = *key.value,
      .links             = {ledger::operations::getCompetitionLink(request.tournament_id())},
      .reads             = {poolAccount, feeIncomeAccount, chipIssuerAccount},
      .planner_input     = "close",
      .close_after       = {poolAccount, chipIssuerAccount},
    },
    // Already closed: nothing to do.
    [poolAccount, feeIncomeAccount](const ledger::BalanceView& balances) noexcept
    {
      return balances.getStatus(poolAccount) == ledger::AccountStatus::Open
               ? ledger::operations::moves({ledger::operations::transferIfAny(poolAccount, feeIncomeAccount, balances.getBalance(poolAccount))})
               : ledger::planned({});
    });
}
