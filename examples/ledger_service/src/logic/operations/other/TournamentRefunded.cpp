#include "logic/operations/Accounts.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/Links.hpp"
#include "logic/operations/MoneyConfigs.hpp"
#include "logic/operations/RefusalWords.hpp"
#include "logic/operations/Transfers.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "logic/operations/other/BurnAll.hpp"
#include "logic/operations/other/OptionalTransfers.hpp"
#include "logic/operations/other/OtherOperations.hpp"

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
      .planner_input     = "burn:" + heldAccount.toJson(),
    },
    other::burnAll(heldAccount, chipIssuerAccount));
}

} // namespace ledger::operations::tournament
