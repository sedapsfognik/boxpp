#include "ledger/core/StableText.hpp"
#include "ledger/templates/Accounts.hpp"
#include "ledger/templates/JournalEntries.hpp"
#include "ledger/templates/Links.hpp"
#include "ledger/templates/MoneyConfigs.hpp"
#include "ledger/templates/RefusalWords.hpp"
#include "ledger/templates/Transfers.hpp"
#include "ledger/templates/chart/TemplateVersions.hpp"
#include "ledger/templates/other/BurnAll.hpp"
#include "ledger/templates/other/OptionalTransfers.hpp"
#include "ledger/templates/other/OtherTemplates.hpp"

namespace ledger::templates::tournament
{

Result<JournalEntrySpec> refunded(const TournamentRefunded& request) noexcept
{
  const MoneyConfig moneyConfig = moneyConfigOf(request.buy_in());
  if (moneyConfigOf(request.fee()) != moneyConfig)
  {
    return Result<JournalEntrySpec>::fail(notOneMoneyConfig());
  }
  const Account availableAccount  = playerAvailableAccount(request.player_id(), moneyConfig);
  const Account heldAccount       = playerInPlayAccount(request.player_id(), request.chip_config(), request.session_id());
  const Account chipIssuerAccount = tournamentChipIssuerAccount(request.tournament_id(), request.chip_config());
  return journalEntrySpec(
    {
      .template_id      = JournalTemplate::TournamentRefunded,
      .template_version = chart::version1(),
      .reason_id        = request.reason_id(),
      .idempotency_key  = request.idempotency_key(),
      .links            = {competitionLink(request.tournament_id())},
      .transfers        = other::transfersThatMove({
        other::transferIfAny(tournamentPoolAccount(request.tournament_id(), moneyConfig), availableAccount, request.buy_in().amount()),
        other::transferIfAny(houseFeeIncomeAccount(moneyConfig), availableAccount, request.fee().amount()),
      }),
      .reads            = {heldAccount, chipIssuerAccount},
      .planner_input    = "burn:" + stableText(heldAccount),
    },
    other::burnAll(heldAccount, chipIssuerAccount));
}

} // namespace ledger::templates::tournament
