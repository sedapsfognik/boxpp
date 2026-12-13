#include "OtherShared.hpp"
#include "ledger/templates/Chart.hpp"
#include "ledger/templates/other/OtherTemplates.hpp"

namespace ledger::templates::tournament
{

R cashedOut(const TournamentCashedOut& request) noexcept
{
  const Account heldAccount       = playerInPlayAccount(request.player_id(), request.money_config(), request.session_id());
  const Account chipIssuerAccount = tournamentChipIssuerAccount(request.tournament_id(), request.money_config());
  return spec(
    {
      .template_id      = JournalTemplate::TournamentCashedOut,
      .template_version = chart::version1(),
      .reason_id        = UpdateBalanceReason::TournamentCashout,
      .idempotency_key  = request.idempotency_key(),
      .links            = {competitionLink(request.tournament_id())},
      .reads            = {heldAccount, chipIssuerAccount},
      .planner_input    = "burn:" + toText(heldAccount),
    },
    other::burnAll(heldAccount, chipIssuerAccount));
}

} // namespace ledger::templates::tournament
