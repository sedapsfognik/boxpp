#include "HandPlayer.hpp"
#include "ledger/core/AsCents.hpp"
#include "ledger/core/CheckedArithmetic.hpp"
#include "ledger/core/Planner.hpp"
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
#include <vector>

#include <boxpp/CheckedAccess.hpp>

namespace ledger::templates::poker
{

namespace
{

// A hand posts its rake and rake points to one of this many shards.
constexpr std::uint32_t kHandRakeShards = 16;

// The rules of the request no type states: each player once, every net in the rake's money config,
// sums that fit a Cents, results that balance the rake, participation where there is rake. The
// error, or nullopt.
std::optional<std::string> checkHand(const PokerHandNetsSettled& request, const MoneyConfig& moneyConfig) noexcept
{
  const Cents rakeAmount = asCents(request.rake().amount());
  std::set<PlayerId> seen;
  Cents sum            = asCents(0);
  std::int64_t weights = 0;
  for (const HandPlayer& handPlayer : request.players())
  {
    const std::string player = std::to_string(handPlayer.player_id().value());
    if (!seen.insert(handPlayer.player_id()).second)
    {
      return "player " + player + " listed twice";
    }
    if (moneyConfigOf(handPlayer.net()) != moneyConfig)
    {
      return "the net of player " + player + " isn't in the rake's money type and currency";
    }
    const std::optional<Cents> nextSum            = checked::add(sum, handPlayer.net().amount());
    const std::optional<std::int64_t> nextWeights = checked::add(weights, handPlayer.participation().value());
    if (!nextSum || !nextWeights || !checked::neg(handPlayer.net().amount()))
    {
      return "the results or participations of the hand overflow";
    }
    sum     = *nextSum;
    weights = *nextWeights;
  }
  if (rakeAmount > std::numeric_limits<std::int64_t>::max() / chart::kRakePointsPerMinor)
  {
    return "the rake is too large to count in points";
  }
  const std::optional<Cents> total = checked::add(sum, rakeAmount);
  if (!total || *total != 0)
  {
    return "results don't balance the rake: they sum to " + std::to_string(sum.value()) + ", rake is " + std::to_string(rakeAmount.value());
  }
  if (rakeAmount > 0 && weights == 0)
  {
    return "the hand has rake but no participation";
  }
  return std::nullopt;
}

// Losers pay the winners, then the rake: the rake is the last "winner", so no table account dips
// below zero inside the journal entry and the house takes exactly what the pots were raked.
Result<std::vector<TransferLine>> losersPayWinners(const PokerHandNetsSettled& request, const MoneyConfig& moneyConfig, const Account& rakeAccount) noexcept
{
  const RefId& tableId   = request.table_id();
  const Cents rakeAmount = asCents(request.rake().amount());
  std::vector<std::pair<PlayerId, Cents>> losers;
  std::vector<std::pair<std::optional<PlayerId>, Cents>> winners;
  for (const HandPlayer& handPlayer : request.players())
  {
    const Cents net = handPlayer.net().amount();
    if (net < 0)
    {
      losers.emplace_back(handPlayer.player_id(), asCents(-net));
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
      std::pair<std::optional<PlayerId>, Cents>* const next = boxpp::elementAt(winners, winnerIndex);
      if (!next)
      {
        return Result<std::vector<TransferLine>>::fail("the losers owe more than the winners and the rake take");
      }
      auto& [winner, due]             = *next;
      const Cents moved               = std::min(owes, due);
      const Account fromAccount       = playerInPlayAccount(loser, moneyConfig, tableId);
      const Account toAccount         = winner ? playerInPlayAccount(*winner, moneyConfig, tableId) : rakeAccount;
      const Result<TransferLine> line = transfer(fromAccount, toAccount, moved);
      if (!line.value)
      {
        return Result<std::vector<TransferLine>>::fail(line.error);
      }
      transfers.push_back(*line.value);
      owes = asCents(owes - moved);
      due  = asCents(due - moved);
      if (due == 0)
      {
        ++winnerIndex;
      }
    }
  }
  return Result<std::vector<TransferLine>>::of(transfers);
}

// Participation rake, exact, in points: from house_rake_points_issuer on `shard` to each player with
// a share of the rake.
Result<std::vector<TransferLine>>
rakePointsTransfers(const PokerHandNetsSettled& request, const MoneyConfig& rakePointsMoneyConfig, const std::uint32_t shard) noexcept
{
  const std::vector<Cents> points       = splitRakePoints(asCents(request.rake().amount()), request.players());
  const Account rakePointsIssuerAccount = houseRakePointsIssuerAccount(rakePointsMoneyConfig, shard);
  std::vector<TransferLine> transfers;
  std::uint64_t playerIndex = 0;
  for (const HandPlayer& handPlayer : request.players())
  {
    const Cents* const mine = boxpp::elementAt(points, playerIndex++);
    if (!mine || *mine <= 0)
    {
      continue;
    }
    const Result<TransferLine> line = transfer(rakePointsIssuerAccount, playerRakePointsAccount(handPlayer.player_id(), rakePointsMoneyConfig), *mine);
    if (!line.value)
    {
      return Result<std::vector<TransferLine>>::fail(line.error);
    }
    transfers.push_back(*line.value);
  }
  return Result<std::vector<TransferLine>>::of(transfers);
}

// The table account of each player who left with the hand, and that player's net in it.
std::vector<std::pair<Account, Cents>> leavingPlayers(const PokerHandNetsSettled& request, const MoneyConfig& moneyConfig) noexcept
{
  std::vector<std::pair<Account, Cents>> leaving;
  for (const HandPlayer& handPlayer : request.players())
  {
    if (handPlayer.left_table())
    {
      leaving.emplace_back(playerInPlayAccount(handPlayer.player_id(), moneyConfig, request.table_id()), handPlayer.net().amount());
    }
  }
  return leaving;
}

// The planner input of the hand: the ids of the players who left, each followed by ';'.
std::string leavingPlannerInput(const PokerHandNetsSettled& request) noexcept
{
  std::string plannerInput;
  for (const HandPlayer& handPlayer : request.players())
  {
    if (handPlayer.left_table())
    {
      plannerInput += std::to_string(handPlayer.player_id().value()) + ";";
    }
  }
  return plannerInput;
}

// Finalization: a player who left closes their table account when the hand empties it. None when
// nobody left.
Planner closeLeavers(const std::vector<std::pair<Account, Cents>>& leaving) noexcept
{
  if (leaving.empty())
  {
    return Planner{};
  }
  return [leaving](const BalanceView& balances) noexcept
  {
    std::vector<Account> close;
    for (const auto& [inPlayAccount, net] : leaving)
    {
      if (balances.status(inPlayAccount) == AccountStatus::Open && checked::add(balances.balance(inPlayAccount), net) == std::optional<Cents>(asCents(0)))
      {
        close.push_back(inPlayAccount);
      }
    }
    return planned({}, std::move(close));
  };
}

} // namespace

Result<JournalEntrySpec> handNetsSettled(const PokerHandNetsSettled& request) noexcept
{
  if (request.players().empty())
  {
    return Result<JournalEntrySpec>::fail("hand has no players");
  }
  const MoneyConfig moneyConfig = moneyConfigOf(request.rake());
  if (const std::optional<std::string> error = checkHand(request, moneyConfig))
  {
    return Result<JournalEntrySpec>::fail(*error);
  }
  const std::optional<MoneyConfig> rakePointsMoneyConfig = chart::rakePointsMoneyConfig(moneyConfig);
  if (request.rake().amount().value() > 0 && !rakePointsMoneyConfig)
  {
    return Result<JournalEntrySpec>::fail("money type " + ledger_api::toStringStd(moneyConfig.money_type_id()) + " is never raked");
  }

  const std::uint32_t shard                       = shardOf(request.hand_id(), kHandRakeShards);
  const Result<std::vector<TransferLine>> payouts = losersPayWinners(request, moneyConfig, houseRakeAccount(moneyConfig, shard));
  if (!payouts.value)
  {
    return Result<JournalEntrySpec>::fail(payouts.error);
  }
  std::vector<TransferLine> transfers = *payouts.value;
  if (rakePointsMoneyConfig)
  {
    const Result<std::vector<TransferLine>> points = rakePointsTransfers(request, *rakePointsMoneyConfig, shard);
    if (!points.value)
    {
      return Result<JournalEntrySpec>::fail(points.error);
    }
    transfers.insert(transfers.end(), points.value->begin(), points.value->end());
  }
  if (transfers.empty())
  {
    return Result<JournalEntrySpec>::fail("hand moves no money");
  }

  const std::vector<std::pair<Account, Cents>> leaving = leavingPlayers(request, moneyConfig);
  std::vector<Account> reads;
  for (const auto& [inPlayAccount, net] : leaving)
  {
    reads.push_back(inPlayAccount);
  }
  return journalEntrySpec(
    {
      .template_id      = JournalTemplate::PokerHandNetsSettled,
      .template_version = chart::version1(),
      .reason_id        = request.reason_id(),
      .idempotency_key  = request.idempotency_key(),
      .links            = {gameSessionLink(request.table_id()), gameRoundLink(request.hand_id())},
      .transfers        = std::move(transfers),
      .reads            = std::move(reads),
      .planner_input    = leavingPlannerInput(request),
    },
    closeLeavers(leaving));
}

} // namespace ledger::templates::poker
