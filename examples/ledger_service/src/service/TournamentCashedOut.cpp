#include "logic/operations/Accounts.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/Links.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "logic/operations/other/BurnAll.hpp"
#include "logic/operations/other/OtherOperations.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::tournamentCashedOut(const TournamentCashedOut& request) noexcept
{
  return getReceiptOfPosting(planTournamentCashedOut(request));
}

ledger::Result<ledger::JournalEntrySpec> LedgerService::planTournamentCashedOut(const TournamentCashedOut& request) noexcept
{
  const Account heldAccount       = ledger::operations::getPlayerInPlayAccount(request.player_id(), request.money_config(), request.session_id());
  const Account chipIssuerAccount = ledger::operations::getTournamentChipIssuerAccount(request.tournament_id(), request.money_config());
  return ledger::operations::getJournalEntrySpec(
    {
      .operation_id      = ledger::LedgerOperation::TournamentCashedOut,
      .operation_version = ledger::chart::version1(),
      .reason_id         = ledger::UpdateBalanceReason::TournamentCashout,
      .idempotency_key   = request.idempotency_key(),
      .links             = {ledger::operations::getCompetitionLink(request.tournament_id())},
      .reads             = {heldAccount, chipIssuerAccount},
      .planner_input     = "burn:" + heldAccount.toJson(),
    },
    ledger::operations::other::burnAll(heldAccount, chipIssuerAccount));
}
