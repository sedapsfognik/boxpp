#include "OtherShared.hpp"
#include "ledger/templates/Chart.hpp"
#include "ledger/templates/other/OtherTemplates.hpp"

namespace ledger::templates::tournament
{

R refunded(const TournamentRefunded& request) noexcept
{
  const MoneyConfig moneyConfig = moneyConfigOf(request.buy_in());
  if (moneyConfigOf(request.fee()) != moneyConfig)
  {
    return R::fail(other::notOneMoneyConfig());
  }
  const Account availableAccount  = playerAvailableAccount(request.player_id(), moneyConfig);
  const Account heldAccount       = playerInPlayAccount(request.player_id(), request.chip_config(), request.session_id());
  const Account chipIssuerAccount = tournamentChipIssuerAccount(request.tournament_id(), request.chip_config());
  return spec(
    {
      .template_id      = JournalTemplate::TournamentRefunded,
      .template_version = chart::version1(),
      .reason_id        = request.reason_id(),
      .idempotency_key  = request.idempotency_key(),
      .links            = {competitionLink(request.tournament_id())},
      .transfers        = other::moving({
        other::transferIfAny(tournamentPoolAccount(request.tournament_id(), moneyConfig), availableAccount, request.buy_in().amount()),
        other::transferIfAny(houseFeeIncomeAccount(moneyConfig), availableAccount, request.fee().amount()),
      }),
      .reads            = {heldAccount, chipIssuerAccount},
      .planner_input    = "burn:" + toText(heldAccount),
    },
    other::burnAll(heldAccount, chipIssuerAccount));
}

} // namespace ledger::templates::tournament
