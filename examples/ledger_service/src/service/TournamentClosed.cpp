#include "logic/core/AsResult.hpp"
#include "logic/core/Plans.hpp"
#include "logic/operations/Accounts.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/Links.hpp"
#include "logic/operations/Transfers.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "logic/operations/other/OtherOperations.hpp"
#include "service/LedgerService.hpp"

Receipt LedgerService::tournamentClosed(const TournamentClosed& request) noexcept
{
  return getReceiptOfPosting(planTournamentClosed(request));
}

ledger::Result<ledger::JournalEntrySpec> LedgerService::planTournamentClosed(const TournamentClosed& request) noexcept
{
  const ledger::Result<ledger::IdempotencyKey> key =
    ledger::asResult(ledger::IdempotencyKey::create("tournament:" + request.tournamentId().value() + ":close"));

  if (!key.value)
  {
    return ledger::Result<ledger::JournalEntrySpec>::fail(key.error);
  }

  const Account poolAccount       = ledger::operations::getTournamentPoolAccount(request.tournamentId(), request.moneyConfig());
  const Account feeIncomeAccount  = ledger::operations::getHouseFeeIncomeAccount(request.moneyConfig(), request.tournamentId());
  const Account chipIssuerAccount = ledger::operations::getTournamentChipIssuerAccount(request.tournamentId(), request.chipConfig());
  return ledger::operations::getJournalEntrySpec(
    {
      .operationId      = ledger::LedgerOperation::TournamentClosed,
      .operationVersion = ledger::chart::version1(),
      .reasonId         = ledger::UpdateBalanceReason::TournamentClosed,
      .idempotencyKey   = *key.value,
      .links            = {ledger::operations::getCompetitionLink(request.tournamentId())},
      .reads            = {poolAccount, feeIncomeAccount, chipIssuerAccount},
      .plannerInput     = "close",
      .closeAfter       = {poolAccount, chipIssuerAccount},
    },
    // Already closed: nothing to do.
    [poolAccount, feeIncomeAccount](const ledger::BalanceView& balances) noexcept
    {
      return balances.getStatus(poolAccount) == ledger::AccountStatus::Open
               ? ledger::operations::moves({ledger::operations::transferIfAny(poolAccount, feeIncomeAccount, balances.getBalance(poolAccount))})
               : ledger::planned({});
    });
}
