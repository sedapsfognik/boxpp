#include "logic/operations/poker/AllocateHand.hpp"

#include "HandAllocationValidator.hpp"
#include "HandEdgeValidator.hpp"
#include "PlayerNetValidator.hpp"
#include "Pot.hpp"
#include "PotContribution.hpp"
#include "PotWinner.hpp"
#include "logic/core/AsCents.hpp"
#include "logic/core/AsResult.hpp"
#include "logic/core/CheckedArithmetic.hpp"
#include "logic/core/ExpectValid.hpp"
#include "logic/core/ProtocolTypes.hpp"

#include <algorithm>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include <boxpp/CheckedAccess.hpp>

namespace ledger::operations::poker
{

namespace
{

// Largest-remainder split of `total` by `weights` (plain numbers: contributions or winners' shares);
// ties go to the lower index.
std::vector<Cents> splitByWeights(const Cents& total, const std::vector<std::int64_t>& weights) noexcept
{
  // The callers' weights are positive and `total` is at least 0; anything else gets nothing.
  __int128 weightSum = 0;
  for (const std::int64_t weight : weights)
  {
    if (weight <= 0)
    {
      return std::vector<Cents>(weights.size(), asCents(0));
    }

    weightSum += weight;
  }

  if (weightSum <= 0 || total < 0)
  {
    return std::vector<Cents>(weights.size(), asCents(0));
  }

  std::vector<std::int64_t> shares;
  shares.reserve(weights.size());
  std::vector<std::pair<__int128, std::uint64_t>> remainders; // (remainder, index)
  __int128 given = 0;
  for (const std::int64_t weight : weights)
  {
    const __int128 scaled    = static_cast<__int128>(total.value()) * weight;
    const std::int64_t share = static_cast<std::int64_t>(scaled / weightSum); // at most total: weight <= weightSum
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
  __int128 left = total.value() - given;
  for (const auto& [remainder, index] : remainders)
  {
    if (left <= 0)
    {
      break;
    }

    if (std::int64_t* const share = boxpp::elementAt(shares, index))
    {
      *share += 1;
      --left;
    }
  }

  std::vector<Cents> sharesAsCents;
  sharesAsCents.reserve(shares.size());
  for (const std::int64_t share : shares)
  {
    sharesAsCents.push_back(asCents(share));
  }

  return sharesAsCents;
}

// One movement of a hand: `amount` (more than 0) from a player to a winner, or to the rake.
Result<HandEdge> getHandEdge(const PlayerId& from, const std::optional<PlayerId>& to, const Cents& amount, const std::uint32_t pot) noexcept
{
  const Result<PositiveCents> moved = asResult(PositiveCents::create(amount.value()));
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
Result<std::vector<std::int64_t>> getContributions(const Pot& pot, const std::string& where) noexcept
{
  std::set<PlayerId> seen;
  std::vector<std::int64_t> contributions;
  Cents total = asCents(0);
  for (const PotContribution& contribution : pot.contributions())
  {
    if (!seen.insert(contribution.player_id()).second)
    {
      return Result<std::vector<std::int64_t>>::fail(where + "player contributes twice");
    }

    contributions.push_back(contribution.amount().value());
    const std::optional<Cents> sum = checked::add(total, asCents(contribution.amount()));
    if (!sum)
    {
      return Result<std::vector<std::int64_t>>::fail(where + "contributions overflow");
    }

    total = *sum;
  }

  if (pot.rake().value() > total)
  {
    return Result<std::vector<std::int64_t>>::fail(where + "rake must be within the pot");
  }

  return Result<std::vector<std::int64_t>>::of(contributions);
}

// A pot's winners' shares as weights (each winner once), or the error; `where` names the pot.
Result<std::vector<std::int64_t>> getWinnerShares(const Pot& pot, const std::string& where) noexcept
{
  std::set<PlayerId> seen;
  std::vector<std::int64_t> shares;
  for (const PotWinner& potWinner : pot.winners())
  {
    if (!seen.insert(potWinner.player_id()).second)
    {
      return Result<std::vector<std::int64_t>>::fail(where + "winner listed twice");
    }

    shares.push_back(potWinner.share().value());
  }

  return Result<std::vector<std::int64_t>>::of(shares);
}

// The movements of one pot (steps 1 and 2 of allocateHand, AllocateHand.hpp), or the error.
Result<std::vector<HandEdge>> getPotEdges(const Pot& pot, const std::uint32_t potIndex) noexcept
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

  const Result<std::vector<std::int64_t>> contributions = getContributions(pot, where);
  if (!contributions.value)
  {
    return Result<std::vector<HandEdge>>::fail(contributions.error);
  }

  const Result<std::vector<std::int64_t>> winnerShares = getWinnerShares(pot, where);
  if (!winnerShares.value)
  {
    return Result<std::vector<HandEdge>>::fail(winnerShares.error);
  }

  std::vector<HandEdge> edges;
  const std::vector<Cents> rakeShares = splitByWeights(asCents(pot.rake()), *contributions.value);
  std::uint64_t contributionIndex     = 0;
  for (const PotContribution& contribution : pot.contributions())
  {
    const Cents* const rakeShare = boxpp::elementAt(rakeShares, contributionIndex++);
    if (!rakeShare)
    {
      return Result<std::vector<HandEdge>>::fail(where + "the rake split lost a contribution");
    }

    if (*rakeShare > 0)
    {
      const Result<HandEdge> handEdge = getHandEdge(contribution.player_id(), std::nullopt, *rakeShare, potIndex);
      if (!handEdge.value)
      {
        return Result<std::vector<HandEdge>>::fail(where + handEdge.error);
      }

      edges.push_back(*handEdge.value);
    }

    const std::vector<Cents> prizes = splitByWeights(asCents(contribution.amount() - *rakeShare), *winnerShares.value);
    std::uint64_t winnerIndex       = 0;
    for (const PotWinner& winner : pot.winners())
    {
      const Cents* const prize = boxpp::elementAt(prizes, winnerIndex++);
      if (!prize || *prize == 0 || winner.player_id() == contribution.player_id())
      {
        continue;
      }

      const Result<HandEdge> handEdge = getHandEdge(contribution.player_id(), winner.player_id(), *prize, potIndex);
      if (!handEdge.value)
      {
        return Result<std::vector<HandEdge>>::fail(where + handEdge.error);
      }

      edges.push_back(*handEdge.value);
    }
  }

  return Result<std::vector<HandEdge>>::of(edges);
}

// Every player an edge moves, with what the edges add up to for them, by player id.
Result<std::vector<PlayerNet>> getNets(const std::vector<HandEdge>& edges) noexcept
{
  std::map<PlayerId, Cents> net;
  for (const HandEdge& edge : edges)
  {
    Cents& from                     = net.try_emplace(edge.from_player_id(), asCents(0)).first->second;
    const std::optional<Cents> lost = checked::sub(from, asCents(edge.amount()));
    if (!lost)
    {
      return Result<std::vector<PlayerNet>>::fail("a player's net overflows");
    }

    from = *lost;
    if (const std::optional<PlayerId>& winner = edge.to_player_id())
    {
      Cents& to                      = net.try_emplace(*winner, asCents(0)).first->second;
      const std::optional<Cents> won = checked::add(to, asCents(edge.amount()));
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
    nets.push_back(expectValid(PlayerNetValidator::create({
                                 .player_id = player,
                                 .net       = amount,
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
  Cents rake             = asCents(0);
  std::uint32_t potIndex = 0;
  for (const Pot& pot : hand.pots())
  {
    const Result<std::vector<HandEdge>> potEdges = getPotEdges(pot, potIndex);
    if (!potEdges.value)
    {
      return Result<HandAllocation>::fail(potEdges.error);
    }

    edges.insert(edges.end(), potEdges.value->begin(), potEdges.value->end());
    const std::optional<Cents> sum = checked::add(rake, asCents(pot.rake()));
    if (!sum)
    {
      return Result<HandAllocation>::fail("the hand's rake overflows");
    }

    rake = *sum;
    ++potIndex;
  }

  const Result<std::vector<PlayerNet>> nets = getNets(edges);
  if (!nets.value)
  {
    return Result<HandAllocation>::fail(nets.error);
  }

  const Result<CentsOrZero> total = asResult(CentsOrZero::create(rake.value()));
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

} // namespace ledger::operations::poker
