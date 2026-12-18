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
#include "service/LedgerService.hpp"

#include <algorithm>
#include <optional>
#include <string>

Receipt LedgerService::tournamentPrizeAwarded(const TournamentPrizeAwarded& request) noexcept
{
  return getReceiptOfPosting(planTournamentPrizeAwarded(request));
}

ledger::Result<ledger::JournalEntrySpec> LedgerService::planTournamentPrizeAwarded(const TournamentPrizeAwarded& request) noexcept
{
  const ledger::Result<ledger::IdempotencyKey> key =
    ledger::asResult(ledger::IdempotencyKey::create("tournament:" + request.tournament_id().value() + ":prize:" + request.prize_id().value()));

  if (!key.value)
  {
    return ledger::Result<ledger::JournalEntrySpec>::fail(key.error);
  }

  const MoneyConfig moneyConfig = ledger::operations::getMoneyConfig(request.funds());
  const ledger::Cents amount    = ledger::asCents(request.funds().amount());
  const Account poolAccount     = ledger::operations::getTournamentPoolAccount(request.tournament_id(), moneyConfig);
  const Account overlayAccount  = ledger::operations::getHouseOverlayExpenseAccount(moneyConfig, request.tournament_id());
  const Account winnerAccount   = ledger::operations::getPlayerAvailableAccount(request.player_id(), moneyConfig);
  return ledger::operations::getJournalEntrySpec(
    {
      .operation_id      = ledger::LedgerOperation::TournamentPrizeAwarded,
      .operation_version = ledger::chart::version1(),
      .reason_id         = ledger::UpdateBalanceReason::AwardTournamentPrizes,
      .idempotency_key   = *key.value,
      .links             = {ledger::operations::getCompetitionLink(request.tournament_id())},
      .reads             = {poolAccount, overlayAccount, winnerAccount},
      .planner_input     = request.player_id().toString() + ";" + amount.toString(),
    },
    // The overlay first: the pool never goes below zero, not even inside the entry.
    [amount, poolAccount, overlayAccount, winnerAccount](const ledger::BalanceView& balances) noexcept
    {
      const std::optional<ledger::Cents> lacking = ledger::checked::sub(amount, balances.getBalance(poolAccount));

      if (!lacking)
      {
        return ledger::rejected("tournament pool: a balance out of range");
      }

      return ledger::operations::moves({ledger::operations::transferIfAny(overlayAccount, poolAccount, std::max(ledger::asCents(0), *lacking)),
                                        ledger::operations::transferIfAny(poolAccount, winnerAccount, amount)});
    });
}
