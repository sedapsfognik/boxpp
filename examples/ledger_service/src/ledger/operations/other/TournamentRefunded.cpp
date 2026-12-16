#include "ledger/core/JsonText.hpp"
#include "ledger/operations/Accounts.hpp"
#include "ledger/operations/JournalEntries.hpp"
#include "ledger/operations/Links.hpp"
#include "ledger/operations/MoneyConfigs.hpp"
#include "ledger/operations/RefusalWords.hpp"
#include "ledger/operations/Transfers.hpp"
#include "ledger/operations/chart/LedgerOperationVersions.hpp"
#include "ledger/operations/other/BurnAll.hpp"
#include "ledger/operations/other/OptionalTransfers.hpp"
#include "ledger/operations/other/OtherOperations.hpp"

namespace ledger::operations::tournament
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
      .operation_id      = LedgerOperation::TournamentRefunded,
      .operation_version = chart::version1(),
      .reason_id         = request.reason_id(),
      .idempotency_key   = request.idempotency_key(),
      .links             = {competitionLink(request.tournament_id())},
      .transfers         = other::transfersThatMove({
        other::transferIfAny(tournamentPoolAccount(request.tournament_id(), moneyConfig), availableAccount, request.buy_in().amount()),
        other::transferIfAny(houseFeeIncomeAccount(moneyConfig, request.player_id()), availableAccount, request.fee().amount()),
      }),
      .reads             = {heldAccount, chipIssuerAccount},
      .planner_input     = "burn:" + jsonText(heldAccount),
    },
    other::burnAll(heldAccount, chipIssuerAccount));
}

} // namespace ledger::operations::tournament
