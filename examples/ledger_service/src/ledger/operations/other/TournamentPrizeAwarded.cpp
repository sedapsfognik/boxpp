#include "ledger/core/AsCents.hpp"
#include "ledger/core/AsResult.hpp"
#include "ledger/core/CheckedArithmetic.hpp"
#include "ledger/core/Plans.hpp"
#include "ledger/operations/Accounts.hpp"
#include "ledger/operations/JournalEntries.hpp"
#include "ledger/operations/Links.hpp"
#include "ledger/operations/MoneyConfigs.hpp"
#include "ledger/operations/Transfers.hpp"
#include "ledger/operations/chart/LedgerOperationVersions.hpp"
#include "ledger/operations/other/OtherOperations.hpp"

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
