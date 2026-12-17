#include "logic/operations/Accounts.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/Links.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "logic/operations/other/BurnAll.hpp"
#include "logic/operations/other/OtherOperations.hpp"

namespace ledger::operations::tournament
{

Result<JournalEntrySpec> cashedOut(const TournamentCashedOut& request) noexcept
{
  const Account heldAccount       = playerInPlayAccount(request.player_id(), request.money_config(), request.session_id());
  const Account chipIssuerAccount = tournamentChipIssuerAccount(request.tournament_id(), request.money_config());
  return journalEntrySpec(
    {
      .operation_id      = LedgerOperation::TournamentCashedOut,
      .operation_version = chart::version1(),
      .reason_id         = UpdateBalanceReason::TournamentCashout,
      .idempotency_key   = request.idempotency_key(),
      .links             = {competitionLink(request.tournament_id())},
      .reads             = {heldAccount, chipIssuerAccount},
      .planner_input     = "burn:" + heldAccount.toJson(),
    },
    other::burnAll(heldAccount, chipIssuerAccount));
}

} // namespace ledger::operations::tournament
