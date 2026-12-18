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
    ledger::asResult(ledger::IdempotencyKey::create("tournament:" + request.tournamentId().value() + ":prize:" + request.prizeId().value()));

  if (!key.value)
  {
    return ledger::Result<ledger::JournalEntrySpec>::fail(key.error);
  }

  const MoneyConfig moneyConfig = ledger::operations::getMoneyConfig(request.funds());
  const ledger::Cents amount    = ledger::asCents(request.funds().amount());
  const Account poolAccount     = ledger::operations::getTournamentPoolAccount(request.tournamentId(), moneyConfig);
  const Account overlayAccount  = ledger::operations::getHouseOverlayExpenseAccount(moneyConfig, request.tournamentId());
  const Account winnerAccount   = ledger::operations::getPlayerAvailableAccount(request.playerId(), moneyConfig);
  return ledger::operations::getJournalEntrySpec(
    {
      .operationId      = ledger::LedgerOperation::TournamentPrizeAwarded,
      .operationVersion = ledger::chart::version1(),
      .reasonId         = ledger::UpdateBalanceReason::AwardTournamentPrizes,
      .idempotencyKey   = *key.value,
      .links            = {ledger::operations::getCompetitionLink(request.tournamentId())},
      .reads            = {poolAccount, overlayAccount, winnerAccount},
      .plannerInput     = request.playerId().toString() + ";" + amount.toString(),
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
