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
#include "service/LedgerService.hpp"

Receipt LedgerService::tournamentRefunded(const TournamentRefunded& request) noexcept
{
  return receiptOfPosting(planTournamentRefunded(request));
}

ledger::Result<ledger::JournalEntrySpec> LedgerService::planTournamentRefunded(const TournamentRefunded& request) noexcept
{
  const MoneyConfig moneyConfig = ledger::operations::moneyConfigOf(request.buy_in());
  if (ledger::operations::moneyConfigOf(request.fee()) != moneyConfig)
  {
    return ledger::Result<ledger::JournalEntrySpec>::fail(ledger::operations::notOneMoneyConfig());
  }

  const Account availableAccount  = ledger::operations::playerAvailableAccount(request.player_id(), moneyConfig);
  const Account heldAccount       = ledger::operations::playerInPlayAccount(request.player_id(), request.chip_config(), request.session_id());
  const Account chipIssuerAccount = ledger::operations::tournamentChipIssuerAccount(request.tournament_id(), request.chip_config());
  return ledger::operations::journalEntrySpec(
    {
      .operation_id      = ledger::LedgerOperation::TournamentRefunded,
      .operation_version = ledger::chart::version1(),
      .reason_id         = request.reason_id(),
      .idempotency_key   = request.idempotency_key(),
      .links             = {ledger::operations::competitionLink(request.tournament_id())},
      .transfers         = ledger::operations::other::transfersThatMove({
        ledger::operations::other::transferIfAny(
          ledger::operations::tournamentPoolAccount(request.tournament_id(), moneyConfig), availableAccount, request.buy_in().amount()),
        ledger::operations::other::transferIfAny(
          ledger::operations::houseFeeIncomeAccount(moneyConfig, request.player_id()), availableAccount, request.fee().amount()),
      }),
      .reads             = {heldAccount, chipIssuerAccount},
      .planner_input     = "burn:" + heldAccount.toJson(),
    },
    ledger::operations::other::burnAll(heldAccount, chipIssuerAccount));
}
