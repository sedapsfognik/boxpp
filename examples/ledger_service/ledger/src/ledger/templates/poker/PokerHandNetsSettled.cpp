#include "ledger/core/CheckedArithmetic.hpp"
#include "ledger/core/Plans.hpp"
#include "ledger/templates/Accounts.hpp"
#include "ledger/templates/JournalEntries.hpp"
#include "ledger/templates/Links.hpp"
#include "ledger/templates/MoneyConfigs.hpp"
#include "ledger/templates/Shards.hpp"
#include "ledger/templates/Transfers.hpp"
#include "ledger/templates/chart/RakePoints.hpp"
#include "ledger/templates/chart/TemplateVersions.hpp"
#include "ledger/templates/poker/PokerTemplates.hpp"
#include "ledger/templates/poker/SplitRakePoints.hpp"

#include <algorithm>
#include <limits>
#include <optional>
#include <set>
#include <string>
#include <utility>

#include <boxpp/CheckedAccess.hpp>

namespace ledger::templates::poker
{

namespace
{

// A hand posts its rake and rake points to one of this many shards.
constexpr std::uint32_t kHandRakeShards = 16;

} // namespace

Result<JournalEntrySpec> handNetsSettled(const PokerHandNetsSettled& request) noexcept
{
  const RefId& tableId = request.table_id();
  if (request.players().empty())
  {
    return Result<JournalEntrySpec>::fail("hand has no players");
  }
  const MoneyConfig moneyConfig = moneyConfigOf(request.rake());
  const Amount rakeAmount       = request.rake().amount().value();
  std::set<PlayerId> seen;
  Amount sum     = 0;
  Amount weights = 0;
  for (const auto& handPlayer : request.players())
  {
    const std::string player = std::to_string(handPlayer.player_id().value());
    if (!seen.insert(handPlayer.player_id()).second)
    {
      return Result<JournalEntrySpec>::fail("player " + player + " listed twice");
    }
    if (moneyConfigOf(handPlayer.net()) != moneyConfig)
    {
      return Result<JournalEntrySpec>::fail("the net of player " + player + " isn't in the rake's money type and currency");
    }
    const auto nextSum     = checked::add(sum, handPlayer.net().amount().value());
    const auto nextWeights = checked::add(weights, handPlayer.participation().value());
    if (!nextSum || !nextWeights || !checked::neg(handPlayer.net().amount().value()))
    {
      return Result<JournalEntrySpec>::fail("the results or participations of the hand overflow");
    }
    sum     = *nextSum;
    weights = *nextWeights;
  }
  if (rakeAmount > std::numeric_limits<Amount>::max() / chart::kRakePointsPerMinor)
  {
    return Result<JournalEntrySpec>::fail("the rake is too large to count in points");
  }
  if (const auto total = checked::add(sum, rakeAmount); !total || *total != 0)
  {
    return Result<JournalEntrySpec>::fail("results don't balance the rake: they sum to " + std::to_string(sum) + ", rake is " + std::to_string(rakeAmount));
  }
  if (rakeAmount > 0 && weights == 0)
  {
    return Result<JournalEntrySpec>::fail("the hand has rake but no participation");
  }
  const auto rakePointsMoneyConfig = chart::rakePointsMoneyConfig(moneyConfig);
  if (rakeAmount > 0 && !rakePointsMoneyConfig)
  {
    return Result<JournalEntrySpec>::fail("money type " + ledger_api::toStringStd(moneyConfig.money_type_id()) + " is never raked");
  }

  const std::uint32_t shard = shardOf(request.hand_id(), kHandRakeShards);
  const Account rakeAccount = houseRakeAccount(moneyConfig, shard);

  // Losers pay the winners, then the rake: the rake is the last "winner", so no table account
  // dips below zero inside the journal entry and the house takes exactly what the pots were raked.
  std::vector<std::pair<PlayerId, Amount>> losers;
  std::vector<std::pair<std::optional<PlayerId>, Amount>> winners;
  for (const auto& handPlayer : request.players())
  {
    const Amount net = handPlayer.net().amount().value();
    if (net < 0)
    {
      losers.emplace_back(handPlayer.player_id(), -net);
    }
    else if (net > 0)
    {
      winners.emplace_back(handPlayer.player_id(), net);
    }
  }
  if (rakeAmount > 0)
  {
    winners.emplace_back(std::nullopt, rakeAmount);
  }
  std::vector<TransferLine> transfers;
  std::uint64_t winnerIndex = 0;
  for (auto& [loser, owes] : losers)
  {
    while (owes > 0)
    {
      auto* const next = boxpp::elementAt(winners, winnerIndex);
      if (!next)
      {
        return Result<JournalEntrySpec>::fail("the losers owe more than the winners and the rake take");
      }
      auto& [winner, due]       = *next;
      const Amount moved        = std::min(owes, due);
      const Account fromAccount = playerInPlayAccount(loser, moneyConfig, tableId);
      const Account toAccount   = winner ? playerInPlayAccount(*winner, moneyConfig, tableId) : rakeAccount;
      const auto line           = transfer(fromAccount, toAccount, moved);
      if (!line.value)
      {
        return Result<JournalEntrySpec>::fail(line.error);
      }
      transfers.push_back(*line.value);
      owes -= moved;
      due -= moved;
      if (due == 0)
      {
        ++winnerIndex;
      }
    }
  }

  // Participation rake, exact, in points.
  if (rakePointsMoneyConfig)
  {
    const auto points                     = splitRakePoints(rakeAmount, request.players());
    const Account rakePointsIssuerAccount = houseRakePointsIssuerAccount(*rakePointsMoneyConfig, shard);
    std::uint64_t playerIndex             = 0;
    for (const auto& handPlayer : request.players())
    {
      const auto* const mine = boxpp::elementAt(points, playerIndex++);
      if (!mine || *mine <= 0)
      {
        continue;
      }
      const auto line = transfer(rakePointsIssuerAccount, playerRakePointsAccount(handPlayer.player_id(), *rakePointsMoneyConfig), *mine);
      if (!line.value)
      {
        return Result<JournalEntrySpec>::fail(line.error);
      }
      transfers.push_back(*line.value);
    }
  }
  if (transfers.empty())
  {
    return Result<JournalEntrySpec>::fail("hand moves no money");
  }

  // Finalization: a player who left closes their table account when the hand empties it.
  std::vector<std::pair<Account, Amount>> leaving;
  std::vector<Account> reads;
  std::string plannerInput;
  for (const auto& handPlayer : request.players())
  {
    if (!handPlayer.left_table())
    {
      continue;
    }
    const Account inPlayAccount = playerInPlayAccount(handPlayer.player_id(), moneyConfig, tableId);
    leaving.emplace_back(inPlayAccount, handPlayer.net().amount().value());
    reads.push_back(inPlayAccount);
    plannerInput += std::to_string(handPlayer.player_id().value()) + ";";
  }
  const auto closeLeavers = [leaving](const BalanceView& balances) noexcept
  {
    std::vector<Account> close;
    for (const auto& [inPlayAccount, net] : leaving)
    {
      if (balances.status(inPlayAccount) == AccountStatus::Open && checked::add(balances.balance(inPlayAccount), net) == std::optional<Amount>(0))
      {
        close.push_back(inPlayAccount);
      }
    }
    return planned({}, std::move(close));
  };
  return journalEntrySpec(
    {
      .template_id      = JournalTemplate::PokerHandNetsSettled,
      .template_version = chart::version1(),
      .reason_id        = request.reason_id(),
      .idempotency_key  = request.idempotency_key(),
      .links            = {gameSessionLink(tableId), gameRoundLink(request.hand_id())},
      .transfers        = std::move(transfers),
      .reads            = std::move(reads),
      .planner_input    = std::move(plannerInput),
    },
    leaving.empty() ? Planner{} : Planner{closeLeavers});
}

} // namespace ledger::templates::poker
