#include "ledger/core/AsResult.hpp"
#include "ledger/core/CheckedArithmetic.hpp"
#include "ledger/core/Plans.hpp"
#include "ledger/templates/Accounts.hpp"
#include "ledger/templates/JournalEntries.hpp"
#include "ledger/templates/Links.hpp"
#include "ledger/templates/MoneyConfigs.hpp"
#include "ledger/templates/Transfers.hpp"
#include "ledger/templates/chart/TemplateVersions.hpp"
#include "ledger/templates/other/OtherTemplates.hpp"

#include <algorithm>
#include <optional>
#include <string>

namespace ledger::templates::tournament
{

Result<JournalEntrySpec> prizeAwarded(const TournamentPrizeAwarded& request) noexcept
{
  const Result<IdempotencyKey> key = asResult(IdempotencyKey::create("tournament:" + request.tournament_id().value() + ":prize:" + request.prize_id().value()));
  if (!key.value)
  {
    return Result<JournalEntrySpec>::fail(key.error);
  }
  const MoneyConfig moneyConfig = moneyConfigOf(request.funds());
  const Amount amount           = request.funds().amount().value();
  const Account poolAccount     = tournamentPoolAccount(request.tournament_id(), moneyConfig);
  const Account overlayAccount  = houseOverlayExpenseAccount(moneyConfig);
  const Account winnerAccount   = playerAvailableAccount(request.player_id(), moneyConfig);
  return journalEntrySpec(
    {
      .template_id      = JournalTemplate::TournamentPrizeAwarded,
      .template_version = chart::version1(),
      .reason_id        = UpdateBalanceReason::AwardTournamentPrizes,
      .idempotency_key  = *key.value,
      .links            = {competitionLink(request.tournament_id())},
      .reads            = {poolAccount, overlayAccount, winnerAccount},
      .planner_input    = std::to_string(request.player_id().value()) + ";" + std::to_string(amount),
    },
    // The overlay first: the pool never goes below zero, not even inside the entry.
    [amount, poolAccount, overlayAccount, winnerAccount](const BalanceView& balances) noexcept
    {
      const std::optional<Amount> lacking = checked::sub(amount, balances.balance(poolAccount));
      if (!lacking)
      {
        return rejected("tournament pool: a balance out of range");
      }
      return moves({transferIfAny(overlayAccount, poolAccount, std::max<Amount>(0, *lacking)), transferIfAny(poolAccount, winnerAccount, amount)});
    });
}

} // namespace ledger::templates::tournament
