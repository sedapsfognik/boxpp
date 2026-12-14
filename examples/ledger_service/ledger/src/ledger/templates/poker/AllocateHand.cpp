#include "ledger/templates/poker/AllocateHand.hpp"

#include "HandAllocationValidator.hpp"
#include "HandEdgeValidator.hpp"
#include "PlayerNetValidator.hpp"
#include "Pot.hpp"
#include "PotContribution.hpp"
#include "PotWinner.hpp"
#include "ledger/core/Amount.hpp"
#include "ledger/core/AsResult.hpp"
#include "ledger/core/CheckedArithmetic.hpp"
#include "ledger/core/ExpectValid.hpp"
#include "ledger/core/ProtocolTypes.hpp"

#include <algorithm>
#include <limits>
#include <map>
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

// Largest-remainder split of `total` by `weights`; ties go to the lower index.
std::vector<Amount> splitByWeights(const Amount total, const std::vector<Amount>& weights) noexcept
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
  std::vector<Amount> shares;
  shares.reserve(weights.size());
  std::vector<std::pair<__int128, std::uint64_t>> remainders; // (remainder, index)
  __int128 given = 0;
  for (const Amount weight : weights)
  {
    const __int128 scaled = static_cast<__int128>(total) * weight;
    const Amount share    = static_cast<Amount>(scaled / weightSum); // at most total: weight <= weightSum
    remainders.emplace_back(scaled % weightSum, shares.size());
    shares.push_back(share);
    given += share;
  }
  std::stable_sort(remainders.begin(),
                   remainders.end(),
                   [](const std::pair<__int128, std::uint64_t>& one, const std::pair<__int128, std::uint64_t>& other) noexcept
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
    if (Amount* const share = boxpp::elementAt(shares, index))
    {
      *share += 1;
      --left;
    }
  }
  return shares;
}

// One movement of a hand: `amount` (more than 0) from a player to a winner, or to the rake.
Result<HandEdge> handEdge(const PlayerId& from, const std::optional<PlayerId>& to, const Amount amount, const std::uint32_t pot) noexcept
{
  const Result<PositiveCents> moved = asResult(PositiveCents::create(amount));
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

// A pot's contributions as weights (each player once), or the error; `where` names the pot.
Result<std::vector<Amount>> contributionsOf(const Pot& pot, const std::string& where) noexcept
{
  std::set<PlayerId> seen;
  std::vector<Amount> contributions;
  Amount total = 0;
  for (const PotContribution& contribution : pot.contributions())
  {
    if (!seen.insert(contribution.player_id()).second)
    {
      return Result<std::vector<Amount>>::fail(where + "player contributes twice");
    }
    contributions.push_back(contribution.amount().value());
    const std::optional<Amount> sum = checked::add(total, contribution.amount().value());
    if (!sum)
    {
      return Result<std::vector<Amount>>::fail(where + "contributions overflow");
    }
    total = *sum;
  }
  if (pot.rake().value() > total)
  {
    return Result<std::vector<Amount>>::fail(where + "rake must be within the pot");
  }
  return Result<std::vector<Amount>>::of(contributions);
}

// A pot's winners' shares as weights (each winner once), or the error; `where` names the pot.
Result<std::vector<Amount>> winnerSharesOf(const Pot& pot, const std::string& where) noexcept
{
  std::set<PlayerId> seen;
  std::vector<Amount> shares;
  for (const PotWinner& potWinner : pot.winners())
  {
    if (!seen.insert(potWinner.player_id()).second)
    {
      return Result<std::vector<Amount>>::fail(where + "winner listed twice");
    }
    shares.push_back(potWinner.share().value());
  }
  return Result<std::vector<Amount>>::of(shares);
}

// The movements of one pot (steps 1 and 2 of allocateHand, AllocateHand.hpp), or the error.
Result<std::vector<HandEdge>> potEdges(const Pot& pot, const std::uint32_t potIndex) noexcept
{
  const std::string where = "pot " + std::to_string(potIndex) + ": ";
  if (pot.contributions().empty())
  {
    return Result<std::vector<HandEdge>>::fail(where + "no contributions");
  }
  if (pot.winners().empty())
  {
    return Result<std::vector<HandEdge>>::fail(where + "no winners");
  }
  const Result<std::vector<Amount>> contributions = contributionsOf(pot, where);
  if (!contributions.value)
  {
    return Result<std::vector<HandEdge>>::fail(contributions.error);
  }
  const Result<std::vector<Amount>> shares = winnerSharesOf(pot, where);
  if (!shares.value)
  {
    return Result<std::vector<HandEdge>>::fail(shares.error);
  }
  std::vector<HandEdge> edges;
  const std::vector<Amount> rakeShares = splitByWeights(pot.rake().value(), *contributions.value);
  std::uint64_t contributionIndex      = 0;
  for (const PotContribution& contribution : pot.contributions())
  {
    const Amount* const rakeShare = boxpp::elementAt(rakeShares, contributionIndex++);
    if (!rakeShare)
    {
      return Result<std::vector<HandEdge>>::fail(where + "the rake split lost a contribution");
    }
    if (*rakeShare > 0)
    {
      const Result<HandEdge> raked = handEdge(contribution.player_id(), std::nullopt, *rakeShare, potIndex);
      if (!raked.value)
      {
        return Result<std::vector<HandEdge>>::fail(where + raked.error);
      }
      edges.push_back(*raked.value);
    }
    const std::vector<Amount> prizes = splitByWeights(contribution.amount().value() - *rakeShare, *shares.value);
    std::uint64_t winnerIndex        = 0;
    for (const PotWinner& winner : pot.winners())
    {
      const Amount* const prize = boxpp::elementAt(prizes, winnerIndex++);
      if (!prize || *prize == 0 || winner.player_id() == contribution.player_id())
      {
        continue;
      }
      const Result<HandEdge> won = handEdge(contribution.player_id(), winner.player_id(), *prize, potIndex);
      if (!won.value)
      {
        return Result<std::vector<HandEdge>>::fail(where + won.error);
      }
      edges.push_back(*won.value);
    }
  }
  return Result<std::vector<HandEdge>>::of(edges);
}

// Every player an edge moves, with what the edges add up to for them, by player id.
Result<std::vector<PlayerNet>> netsOf(const std::vector<HandEdge>& edges) noexcept
{
  std::map<PlayerId, Amount> net;
  for (const HandEdge& edge : edges)
  {
    Amount& from                     = net.try_emplace(edge.from_player_id(), 0).first->second;
    const std::optional<Amount> lost = checked::sub(from, edge.amount().value());
    if (!lost)
    {
      return Result<std::vector<PlayerNet>>::fail("a player's net overflows");
    }
    from = *lost;
    if (const std::optional<PlayerId>& winner = edge.to_player_id())
    {
      Amount& to                      = net.try_emplace(*winner, 0).first->second;
      const std::optional<Amount> won = checked::add(to, edge.amount().value());
      if (!won)
      {
        return Result<std::vector<PlayerNet>>::fail("a player's net overflows");
      }
      to = *won;
    }
  }
  std::vector<PlayerNet> nets;
  nets.reserve(net.size());
  for (const auto& [player, amount] : net)
  {
    const Result<Cents> cents = asResult(Cents::create(amount));
    if (!cents.value)
    {
      return Result<std::vector<PlayerNet>>::fail(cents.error);
    }
    nets.push_back(expectValid(PlayerNetValidator::create({
                                 .player_id = player,
                                 .net       = *cents.value,
                               }),
                               "a player's net"));
  }
  return Result<std::vector<PlayerNet>>::of(nets);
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
    const Result<std::vector<HandEdge>> moved = potEdges(pot, potIndex);
    if (!moved.value)
    {
      return Result<HandAllocation>::fail(moved.error);
    }
    edges.insert(edges.end(), moved.value->begin(), moved.value->end());
    const std::optional<Amount> sum = checked::add(rake, pot.rake().value());
    if (!sum)
    {
      return Result<HandAllocation>::fail("the hand's rake overflows");
    }
    rake = *sum;
    ++potIndex;
  }
  const Result<std::vector<PlayerNet>> nets = netsOf(edges);
  if (!nets.value)
  {
    return Result<HandAllocation>::fail(nets.error);
  }
  const Result<CentsOrZero> total = asResult(CentsOrZero::create(rake));
  if (!total.value)
  {
    return Result<HandAllocation>::fail("the hand's rake: " + total.error);
  }
  return asResult(HandAllocationValidator::create({
    .edges = std::move(edges),
    .nets  = *nets.value,
    .rake  = *total.value,
  }));
}

} // namespace ledger::templates::poker
