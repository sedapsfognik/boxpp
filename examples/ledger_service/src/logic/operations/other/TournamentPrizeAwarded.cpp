#include "logic/core/AsCents.hpp"
#include "logic/core/AsResult.hpp"
#include "logic/core/CheckedArithmetic.hpp"
#include "logic/core/Plans.hpp"
#include "logic/operations/Accounts.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/Links.hpp"
#include "logic/operations/MoneyConfigs.hpp"
#include "logic/operations/Transfers.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "logic/operations/other/OtherOperations.hpp"

#include <algorithm>
#include <optional>
#include <string>

namespace ledger::operations::tournament
{

Result<JournalEntrySpec> prizeAwarded(const TournamentPrizeAwarded& request) noexcept
{
  const Result<IdempotencyKey> key = asResult(IdempotencyKey::create("tournament:" + request.tournament_id().value() + ":prize:" + request.prize_id().value()));
  if (!key.value)
  {
    return Result<JournalEntrySpec>::fail(key.error);
  }

  const MoneyConfig moneyConfig = moneyConfigOf(request.funds());
  const Cents amount            = asCents(request.funds().amount());
  const Account poolAccount     = tournamentPoolAccount(request.tournament_id(), moneyConfig);
  const Account overlayAccount  = houseOverlayExpenseAccount(moneyConfig, request.tournament_id());
  const Account winnerAccount   = playerAvailableAccount(request.player_id(), moneyConfig);
  return journalEntrySpec(
    {
      .operation_id      = LedgerOperation::TournamentPrizeAwarded,
      .operation_version = chart::version1(),
      .reason_id         = UpdateBalanceReason::AwardTournamentPrizes,
      .idempotency_key   = *key.value,
      .links             = {competitionLink(request.tournament_id())},
      .reads             = {poolAccount, overlayAccount, winnerAccount},
      .planner_input     = request.player_id().toString() + ";" + amount.toString(),
    },
    // The overlay first: the pool never goes below zero, not even inside the entry.
    [amount, poolAccount, overlayAccount, winnerAccount](const BalanceView& balances) noexcept
    {
      const std::optional<Cents> lacking = checked::sub(amount, balances.balance(poolAccount));

      if (!lacking)
      {
        return rejected("tournament pool: a balance out of range");
      }

      return moves({transferIfAny(overlayAccount, poolAccount, std::max(asCents(0), *lacking)), transferIfAny(poolAccount, winnerAccount, amount)});
    });
}

} // namespace ledger::operations::tournament
