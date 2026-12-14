#include "ledger/templates/poker/AllocateHand.hpp"

#include "HandAllocationValidator.hpp"
#include "HandEdgeValidator.hpp"
#include "PlayerNetValidator.hpp"
#include "ledger/core/Amount.hpp"
#include "ledger/core/AsResult.hpp"
#include "ledger/core/CheckedArithmetic.hpp"
#include "ledger/core/ExpectValid.hpp"
#include "ledger/core/ProtocolTypes.hpp"

#include <algorithm>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include <boxpp/CheckedAccess.hpp>

namespace ledger::templates::poker
{

namespace
{

// Largest-remainder split of `total` by `weights`; ties go to the lower index.
std::vector<Amount> split(Amount total, const std::vector<Amount>& weights) noexcept
{
  // The callers' weights are positive and `total` is at least 0; anything else gets nothing.
  __int128 weightSum = 0;
  for (const Amount weight : weights)
  {
    if (weight <= 0)
    {
      return std::vector<Amount>(weights.size(), 0);
    }
    weightSum += weight;
  }
  if (weightSum <= 0 || total < 0)
  {
    return std::vector<Amount>(weights.size(), 0);
  }
  std::vector<Amount> out;
  out.reserve(weights.size());
  std::vector<std::pair<__int128, std::uint64_t>> remainders;
  __int128 given = 0;
  for (const Amount weight : weights)
  {
    const __int128 scaled = static_cast<__int128>(total) * weight;
    const Amount share    = static_cast<Amount>(scaled / weightSum); // at most total: weight <= weightSum
    remainders.emplace_back(scaled % weightSum, out.size());
    out.push_back(share);
    given += share;
  }
  std::stable_sort(remainders.begin(),
                   remainders.end(),
                   [](const auto& one, const auto& other) noexcept
                   {
                     return one.first > other.first;
                   });
  // Largest remainder: fewer odd minor units than weights are left over.
  __int128 left = total - given;
  for (const auto& [remainder, index] : remainders)
  {
    if (left <= 0)
    {
      break;
    }
    if (auto* const share = boxpp::elementAt(out, index))
    {
      *share += 1;
      --left;
    }
  }
  return out;
}

// One movement of a hand: `amount` (more than 0) from a player to a winner, or to the rake.
Result<HandEdge> edge(const PlayerId& from, const std::optional<PlayerId>& to, const Amount amount, const std::uint32_t pot) noexcept
{
  const auto moved = asResult(PositiveCents::create(amount));
  if (!moved.value)
  {
    return Result<HandEdge>::fail(moved.error);
  }
  return asResult(HandEdgeValidator::create({
    .from_player_id = from,
    .to_player_id   = to,
    .amount         = *moved.value,
    .pot            = pot,
  }));
}

} // namespace

Result<HandAllocation> allocateHand(const HandSettlement& hand) noexcept
{
  if (hand.pots().empty())
  {
    return Result<HandAllocation>::fail("hand has no pots");
  }
  if (hand.pots().size() > std::numeric_limits<std::uint32_t>::max())
  {
    return Result<HandAllocation>::fail("hand has too many pots");
  }
  std::vector<HandEdge> edges;
  Amount rake            = 0;
  std::uint32_t potIndex = 0;
  for (const Pot& pot : hand.pots())
  {
    const std::string where = "pot " + std::to_string(potIndex) + ": ";
    if (pot.contributions().empty())
    {
      return Result<HandAllocation>::fail(where + "no contributions");
    }
    if (pot.winners().empty())
    {
      return Result<HandAllocation>::fail(where + "no winners");
    }
    std::set<PlayerId> seen;
    std::vector<Amount> contributions;
    Amount total = 0;
    for (const auto& contribution : pot.contributions())
    {
      if (!seen.insert(contribution.player_id()).second)
      {
        return Result<HandAllocation>::fail(where + "player contributes twice");
      }
      contributions.push_back(contribution.amount().value());
      const auto sum = checked::add(total, contribution.amount().value());
      if (!sum)
      {
        return Result<HandAllocation>::fail(where + "contributions overflow");
      }
      total = *sum;
    }
    if (pot.rake().value() > total)
    {
      return Result<HandAllocation>::fail(where + "rake must be within the pot");
    }
    std::set<PlayerId> winnersSeen;
    std::vector<Amount> shares;
    for (const auto& potWinner : pot.winners())
    {
      if (!winnersSeen.insert(potWinner.player_id()).second)
      {
        return Result<HandAllocation>::fail(where + "winner listed twice");
      }
      shares.push_back(potWinner.share().value());
    }

    const std::vector<Amount> rakeShares = split(pot.rake().value(), contributions);
    std::uint64_t contributionIndex      = 0;
    for (const auto& contribution : pot.contributions())
    {
      const auto* const rakeShare = boxpp::elementAt(rakeShares, contributionIndex++);
      if (!rakeShare)
      {
        return Result<HandAllocation>::fail(where + "the rake split lost a contribution");
      }
      if (*rakeShare > 0)
      {
        const auto raked = edge(contribution.player_id(), std::nullopt, *rakeShare, potIndex);
        if (!raked.value)
        {
          return Result<HandAllocation>::fail(where + raked.error);
        }
        edges.push_back(*raked.value);
      }
      const std::vector<Amount> prizes = split(contribution.amount().value() - *rakeShare, shares);
      std::uint64_t winnerIndex        = 0;
      for (const auto& winner : pot.winners())
      {
        const auto* const prize = boxpp::elementAt(prizes, winnerIndex++);
        if (!prize || *prize == 0 || winner.player_id() == contribution.player_id())
        {
          continue;
        }
        const auto won = edge(contribution.player_id(), winner.player_id(), *prize, potIndex);
        if (!won.value)
        {
          return Result<HandAllocation>::fail(where + won.error);
        }
        edges.push_back(*won.value);
      }
    }
    const auto sum = checked::add(rake, pot.rake().value());
    if (!sum)
    {
      return Result<HandAllocation>::fail("the hand's rake overflows");
    }
    rake = *sum;
    ++potIndex;
  }
  std::map<PlayerId, Amount> net;
  for (const auto& handEdge : edges)
  {
    Amount& from    = net.try_emplace(handEdge.from_player_id(), 0).first->second;
    const auto lost = checked::sub(from, handEdge.amount().value());
    if (!lost)
    {
      return Result<HandAllocation>::fail("a player's net overflows");
    }
    from = *lost;
    if (const auto& winner = handEdge.to_player_id())
    {
      Amount& to     = net.try_emplace(*winner, 0).first->second;
      const auto won = checked::add(to, handEdge.amount().value());
      if (!won)
      {
        return Result<HandAllocation>::fail("a player's net overflows");
      }
      to = *won;
    }
  }
  std::vector<PlayerNet> nets;
  nets.reserve(net.size());
  for (const auto& [player, amount] : net)
  {
    const auto cents = asResult(Cents::create(amount));
    if (!cents.value)
    {
      return Result<HandAllocation>::fail(cents.error);
    }
    nets.push_back(expectValid(PlayerNetValidator::create({
                                 .player_id = player,
                                 .net       = *cents.value,
                               }),
                               "a player's net"));
  }
  const auto total = asResult(ledger_api::CentsOrZero::create(rake));
  if (!total.value)
  {
    return Result<HandAllocation>::fail("the hand's rake: " + total.error);
  }
  return asResult(HandAllocationValidator::create({
    .edges = std::move(edges),
    .nets  = std::move(nets),
    .rake  = *total.value,
  }));
}

} // namespace ledger::templates::poker
