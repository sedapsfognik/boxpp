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
  const Account heldAccount       = ledger::operations::getPlayerInPlayAccount(request.playerId(), request.moneyConfig(), request.sessionId());
  const Account chipIssuerAccount = ledger::operations::getTournamentChipIssuerAccount(request.tournamentId(), request.moneyConfig());
  return ledger::operations::getJournalEntrySpec(
    {
      .operationId      = ledger::LedgerOperation::TournamentCashedOut,
      .operationVersion = ledger::chart::version1(),
      .reasonId         = ledger::UpdateBalanceReason::TournamentCashout,
      .idempotencyKey   = request.idempotencyKey(),
      .links            = {ledger::operations::getCompetitionLink(request.tournamentId())},
      .reads            = {heldAccount, chipIssuerAccount},
      .plannerInput     = "burn:" + heldAccount.toJson(),
    },
    ledger::operations::other::burnAll(heldAccount, chipIssuerAccount));
}
