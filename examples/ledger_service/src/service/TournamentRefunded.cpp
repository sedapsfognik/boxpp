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
  return getReceiptOfPosting(planTournamentRefunded(request));
}

ledger::Result<ledger::JournalEntrySpec> LedgerService::planTournamentRefunded(const TournamentRefunded& request) noexcept
{
  const MoneyConfig moneyConfig = ledger::operations::getMoneyConfig(request.buyIn());
  if (ledger::operations::getMoneyConfig(request.fee()) != moneyConfig)
  {
    return ledger::Result<ledger::JournalEntrySpec>::fail(ledger::operations::notOneMoneyConfig());
  }

  const Account availableAccount  = ledger::operations::getPlayerAvailableAccount(request.playerId(), moneyConfig);
  const Account heldAccount       = ledger::operations::getPlayerInPlayAccount(request.playerId(), request.chipConfig(), request.sessionId());
  const Account chipIssuerAccount = ledger::operations::getTournamentChipIssuerAccount(request.tournamentId(), request.chipConfig());
  return ledger::operations::getJournalEntrySpec(
    {
      .operationId      = ledger::LedgerOperation::TournamentRefunded,
      .operationVersion = ledger::chart::version1(),
      .reasonId         = request.reasonId(),
      .idempotencyKey   = request.idempotencyKey(),
      .links            = {ledger::operations::getCompetitionLink(request.tournamentId())},
      .transfers        = ledger::operations::other::transfersThatMove({
        ledger::operations::other::transferIfAny(
          ledger::operations::getTournamentPoolAccount(request.tournamentId(), moneyConfig), availableAccount, request.buyIn().amount()),
        ledger::operations::other::transferIfAny(
          ledger::operations::getHouseFeeIncomeAccount(moneyConfig, request.playerId()), availableAccount, request.fee().amount()),
      }),
      .reads            = {heldAccount, chipIssuerAccount},
      .plannerInput     = "burn:" + heldAccount.toJson(),
    },
    ledger::operations::other::burnAll(heldAccount, chipIssuerAccount));
}
