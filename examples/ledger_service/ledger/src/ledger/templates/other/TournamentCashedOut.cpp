#include "ledger/core/StableText.hpp"
#include "ledger/templates/Accounts.hpp"
#include "ledger/templates/JournalEntries.hpp"
#include "ledger/templates/Links.hpp"
#include "ledger/templates/chart/TemplateVersions.hpp"
#include "ledger/templates/other/BurnAll.hpp"
#include "ledger/templates/other/OtherTemplates.hpp"

namespace ledger::templates::tournament
{

Result<JournalEntrySpec> cashedOut(const TournamentCashedOut& request) noexcept
{
  const Account heldAccount       = playerInPlayAccount(request.player_id(), request.money_config(), request.session_id());
  const Account chipIssuerAccount = tournamentChipIssuerAccount(request.tournament_id(), request.money_config());
  return journalEntrySpec(
    {
      .template_id      = JournalTemplate::TournamentCashedOut,
      .template_version = chart::version1(),
      .reason_id        = UpdateBalanceReason::TournamentCashout,
      .idempotency_key  = request.idempotency_key(),
      .links            = {competitionLink(request.tournament_id())},
      .reads            = {heldAccount, chipIssuerAccount},
      .planner_input    = "burn:" + stableText(heldAccount),
    },
    other::burnAll(heldAccount, chipIssuerAccount));
}

} // namespace ledger::templates::tournament
