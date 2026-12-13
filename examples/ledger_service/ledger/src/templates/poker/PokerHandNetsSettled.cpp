#include "ledger/core/checked.h"
#include "ledger/templates/chart.h"
#include "ledger/templates/poker.h"

#include <algorithm>
#include <limits>
#include <optional>
#include <set>
#include <string>
#include <utility>

#include <boxpp/safe.hpp>

namespace ledger::templates::poker
{

namespace
{

// A hand posts its rake and rake points to one of this many shards.
constexpr std::uint32_t kHandRakeShards = 16;

} // namespace

std::vector<Amount> rakePoints(Amount rake, const std::vector<HandPlayer>& players) noexcept
{
  std::vector<Amount> points;
  points.reserve(players.size());
  __int128 weights = 0;
  for (const auto& p : players)
  {
    weights += p.participation().value();
  }
  // Points that fit an Amount: rake x 10^6 does, and so does every share of it.
  if (rake <= 0 || weights <= 0 || rake > std::numeric_limits<Amount>::max() / chart::kRakePointsPerMinor)
  {
    return std::vector<Amount>(players.size(), 0);
  }
  const __int128 total = static_cast<__int128>(rake) * chart::kRakePointsPerMinor;
  __int128 given       = 0;
  std::vector<std::pair<__int128, std::uint64_t>> remainders; // (remainder, index)
  for (const auto& p : players)
  {
    const __int128 share = total * p.participation().value();    // < 2^63 x 2^63: fits
    const Amount mine    = static_cast<Amount>(share / weights); // at most total
    remainders.emplace_back(share % weights, points.size());
    points.push_back(mine);
    given += mine;
  }
  std::stable_sort(remainders.begin(),
                   remainders.end(),
                   [](const auto& l, const auto& r) noexcept
                   {
                     return l.first > r.first;
                   });
  for (const auto& [remainder, index] : remainders)
  {
    if (given >= total)
    {
      break;
    }
    if (auto* const mine = boxpp::elementAt(points, index))
    {
      ++*mine;
      ++given;
    }
  }
  return points;
}

Result<JournalEntrySpec> handNetsSettled(const PokerHandNetsSettled& request) noexcept
{
  using R              = Result<JournalEntrySpec>;
  const RefId& tableId = request.table_id();
  if (request.players().empty())
  {
    return R::fail("hand has no players");
  }
  const MoneyConfig moneyConfig = moneyConfigOf(request.rake());
  const Amount rakeAmount       = request.rake().amount().value();
  std::set<PlayerId> seen;
  Amount sum     = 0;
  Amount weights = 0;
  for (const auto& p : request.players())
  {
    const std::string player = std::to_string(p.player_id().value());
    if (!seen.insert(p.player_id()).second)
    {
      return R::fail("player " + player + " listed twice");
    }
    if (moneyConfigOf(p.net()) != moneyConfig)
    {
      return R::fail("the net of player " + player + " isn't in the rake's money type and currency");
    }
    const auto nextSum     = checked::add(sum, p.net().amount().value());
    const auto nextWeights = checked::add(weights, p.participation().value());
    if (!nextSum || !nextWeights || !checked::neg(p.net().amount().value()))
    {
      return R::fail("the results or participations of the hand overflow");
    }
    sum     = *nextSum;
    weights = *nextWeights;
  }
  if (rakeAmount > std::numeric_limits<Amount>::max() / chart::kRakePointsPerMinor)
  {
    return R::fail("the rake is too large to count in points");
  }
  if (const auto total = checked::add(sum, rakeAmount); !total || *total != 0)
  {
    return R::fail("results don't balance the rake: they sum to " + std::to_string(sum) + ", rake is " + std::to_string(rakeAmount));
  }
  if (rakeAmount > 0 && weights == 0)
  {
    return R::fail("the hand has rake but no participation");
  }
  const auto rakePointsMoneyConfig = chart::rakePointsMoneyConfig(moneyConfig);
  if (rakeAmount > 0 && !rakePointsMoneyConfig)
  {
    return R::fail("money type " + ledger_api::toStringStd(moneyConfig.money_type_id()) + " is never raked");
  }

  const std::uint32_t shard = shardOf(request.hand_id(), kHandRakeShards);
  const Account rakeAccount = houseRakeAccount(moneyConfig, shard);

  // Losers pay the winners, then the rake: the rake is the last "winner", so no table account
  // dips below zero inside the journal entry and the house takes exactly what the pots were raked.
  std::vector<std::pair<PlayerId, Amount>> losers;
  std::vector<std::pair<std::optional<PlayerId>, Amount>> winners;
  for (const auto& p : request.players())
  {
    const Amount net = p.net().amount().value();
    if (net < 0)
    {
      losers.emplace_back(p.player_id(), -net);
    }
    else if (net > 0)
    {
      winners.emplace_back(p.player_id(), net);
    }
  }
  if (rakeAmount > 0)
  {
    winners.emplace_back(std::nullopt, rakeAmount);
  }
  std::vector<TransferLine> transfers;
  std::uint64_t w = 0;
  for (auto& [loser, owes] : losers)
  {
    while (owes > 0)
    {
      auto* const next = boxpp::elementAt(winners, w);
      if (!next)
      {
        return R::fail("the losers owe more than the winners and the rake take");
      }
      auto& [winner, due]       = *next;
      const Amount moved        = std::min(owes, due);
      const Account fromAccount = playerInPlayAccount(loser, moneyConfig, tableId);
      const Account toAccount   = winner ? playerInPlayAccount(*winner, moneyConfig, tableId) : rakeAccount;
      const auto line           = transfer(fromAccount, toAccount, moved);
      if (!line.value)
      {
        return R::fail(line.error);
      }
      transfers.push_back(*line.value);
      owes -= moved;
      due -= moved;
      if (due == 0)
      {
        ++w;
      }
    }
  }

  // Participation rake, exact, in points.
  if (rakePointsMoneyConfig)
  {
    const auto points                     = rakePoints(rakeAmount, request.players());
    const Account rakePointsIssuerAccount = houseRakePointsIssuerAccount(*rakePointsMoneyConfig, shard);
    std::uint64_t i                       = 0;
    for (const auto& p : request.players())
    {
      const auto* const mine = boxpp::elementAt(points, i++);
      if (!mine || *mine <= 0)
      {
        continue;
      }
      const auto line = transfer(rakePointsIssuerAccount, playerRakePointsAccount(p.player_id(), *rakePointsMoneyConfig), *mine);
      if (!line.value)
      {
        return R::fail(line.error);
      }
      transfers.push_back(*line.value);
    }
  }
  if (transfers.empty())
  {
    return R::fail("hand moves no money");
  }

  // Finalization: a player who left closes their table account when the hand empties it.
  std::vector<std::pair<Account, Amount>> leaving;
  std::vector<Account> reads;
  std::string plannerInput;
  for (const auto& p : request.players())
  {
    if (!p.left_table())
    {
      continue;
    }
    const Account inPlayAccount = playerInPlayAccount(p.player_id(), moneyConfig, tableId);
    leaving.emplace_back(inPlayAccount, p.net().amount().value());
    reads.push_back(inPlayAccount);
    plannerInput += std::to_string(p.player_id().value()) + ";";
  }
  const auto closeLeavers = [leaving](const BalanceView& v) noexcept
  {
    std::vector<Account> close;
    for (const auto& [inPlayAccount, net] : leaving)
    {
      if (v.status(inPlayAccount) == AccountStatus::Open && checked::add(v.balance(inPlayAccount), net) == std::optional<Amount>(0))
      {
        close.push_back(inPlayAccount);
      }
    }
    return planned({}, std::move(close));
  };
  const auto idempotencyKey = made(IdempotencyKey::create("hand:" + tableId.value() + ":" + request.hand_id().value()));
  if (!idempotencyKey.value)
  {
    return R::fail(idempotencyKey.error);
  }
  return spec(
    {
      .template_id      = JournalTemplate::PokerHandNetsSettled,
      .template_version = chart::version1(),
      .reason_id        = request.reason_id(),
      .idempotency_key  = *idempotencyKey.value,
      .links            = {gameSessionLink(tableId), gameRoundLink(request.hand_id())},
      .transfers        = std::move(transfers),
      .reads            = std::move(reads),
      .planner_input    = std::move(plannerInput),
    },
    leaving.empty() ? Planner{} : Planner{closeLeavers});
}

} // namespace ledger::templates::poker
