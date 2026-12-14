#include "ledger/core/JsonText.hpp"
#include "ledger/operations/Accounts.hpp"
#include "ledger/operations/JournalEntries.hpp"
#include "ledger/operations/Links.hpp"
#include "ledger/operations/chart/LedgerOperationVersions.hpp"
#include "ledger/operations/other/BurnAll.hpp"
#include "ledger/operations/other/OtherOperations.hpp"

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
      .planner_input     = "burn:" + jsonText(heldAccount),
    },
    other::burnAll(heldAccount, chipIssuerAccount));
}

} // namespace ledger::operations::tournament
