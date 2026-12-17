#include "logic/core/AsResult.hpp"
#include "logic/core/Plans.hpp"
#include "logic/operations/Accounts.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/Links.hpp"
#include "logic/operations/Transfers.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "logic/operations/other/OtherOperations.hpp"

namespace ledger::operations::tournament
{

Result<JournalEntrySpec> closed(const TournamentClosed& request) noexcept
{
  const Result<IdempotencyKey> key = asResult(IdempotencyKey::create("tournament:" + request.tournament_id().value() + ":close"));
  if (!key.value)
  {
    return Result<JournalEntrySpec>::fail(key.error);
  }

  const Account poolAccount       = tournamentPoolAccount(request.tournament_id(), request.money_config());
  const Account feeIncomeAccount  = houseFeeIncomeAccount(request.money_config(), request.tournament_id());
  const Account chipIssuerAccount = tournamentChipIssuerAccount(request.tournament_id(), request.chip_config());
  return journalEntrySpec(
    {
      .operation_id      = LedgerOperation::TournamentClosed,
      .operation_version = chart::version1(),
      .reason_id         = UpdateBalanceReason::TournamentClosed,
      .idempotency_key   = *key.value,
      .links             = {competitionLink(request.tournament_id())},
      .reads             = {poolAccount, feeIncomeAccount, chipIssuerAccount},
      .planner_input     = "close",
      .close_after       = {poolAccount, chipIssuerAccount},
    },
    // Already closed: nothing to do.
    [poolAccount, feeIncomeAccount](const BalanceView& balances) noexcept
    {
      return balances.status(poolAccount) == AccountStatus::Open ? moves({transferIfAny(poolAccount, feeIncomeAccount, balances.balance(poolAccount))})
                                                                 : planned({});
    });
}

} // namespace ledger::operations::tournament
