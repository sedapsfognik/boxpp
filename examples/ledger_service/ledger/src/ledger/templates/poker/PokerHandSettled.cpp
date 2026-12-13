#include "HandAllocationValidator.hpp"
#include "HandEdgeValidator.hpp"
#include "PlayerNetValidator.hpp"
#include "generated/cpp/types/CentsOrZero.hpp"
#include "ledger/core/CheckedArithmetic.hpp"
#include "ledger/templates/Chart.hpp"
#include "ledger/templates/poker/PokerTemplates.hpp"

#include <algorithm>
#include <limits>
#include <map>
#include <set>
#include <string>

#include <boxpp/CheckedAccess.hpp>

namespace ledger::templates::poker
{

namespace
{

// Largest-remainder split of `total` by `weights`; ties go to the lower index.
std::vector<Amount> split(Amount total, const std::vector<Amount>& weights) noexcept
{
  // The callers' weights are positive and `total` is at least 0; anything else gets nothing.
  __int128 w = 0;
  for (const auto x : weights)
  {
    if (x <= 0)
    {
      return std::vector<Amount>(weights.size(), 0);
    }
    w += x;
  }
  if (w <= 0 || total < 0)
  {
    return std::vector<Amount>(weights.size(), 0);
  }
  std::vector<Amount> out;
  out.reserve(weights.size());
  std::vector<std::pair<__int128, std::uint64_t>> rem;
  __int128 given = 0;
  for (const auto x : weights)
  {
    const __int128 num = static_cast<__int128>(total) * x;
    const Amount share = static_cast<Amount>(num / w); // at most total: x <= w
    rem.emplace_back(num % w, out.size());
    out.push_back(share);
    given += share;
  }
  std::stable_sort(rem.begin(),
                   rem.end(),
                   [](const auto& a, const auto& b) noexcept
                   {
                     return a.first > b.first;
                   });
  // Largest remainder: fewer odd minor units than weights are left over.
  __int128 left = total - given;
  for (const auto& [remainder, index] : rem)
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
  const auto moved = made(PositiveCents::create(amount));
  if (!moved.value)
  {
    return Result<HandEdge>::fail(moved.error);
  }
  return made(HandEdgeValidator::create({
    .from_player_id = from,
    .to_player_id   = to,
    .amount         = *moved.value,
    .pot            = pot,
  }));
}

} // namespace

Result<HandAllocation> allocateHand(const HandSettlement& hand) noexcept
{
  using A = Result<HandAllocation>;
  if (hand.pots().empty())
  {
    return A::fail("hand has no pots");
  }
  if (hand.pots().size() > std::numeric_limits<std::uint32_t>::max())
  {
    return A::fail("hand has too many pots");
  }
  std::vector<HandEdge> edges;
  Amount rake            = 0;
  std::uint32_t potIndex = 0;
  for (const Pot& pot : hand.pots())
  {
    const std::string where = "pot " + std::to_string(potIndex) + ": ";
    if (pot.contributions().empty())
    {
      return A::fail(where + "no contributions");
    }
    if (pot.winners().empty())
    {
      return A::fail(where + "no winners");
    }
    std::set<PlayerId> seen;
    std::vector<Amount> contrib;
    Amount total = 0;
    for (const auto& c : pot.contributions())
    {
      if (!seen.insert(c.player_id()).second)
      {
        return A::fail(where + "player contributes twice");
      }
      contrib.push_back(c.amount().value());
      const auto sum = checked::add(total, c.amount().value());
      if (!sum)
      {
        return A::fail(where + "contributions overflow");
      }
      total = *sum;
    }
    if (pot.rake().value() > total)
    {
      return A::fail(where + "rake must be within the pot");
    }
    std::set<PlayerId> winnersSeen;
    std::vector<Amount> shares;
    for (const auto& w : pot.winners())
    {
      if (!winnersSeen.insert(w.player_id()).second)
      {
        return A::fail(where + "winner listed twice");
      }
      shares.push_back(w.share().value());
    }

    const std::vector<Amount> rakeShares = split(pot.rake().value(), contrib);
    std::uint64_t i                      = 0;
    for (const auto& c : pot.contributions())
    {
      const auto* const rakeShare = boxpp::elementAt(rakeShares, i++);
      if (!rakeShare)
      {
        return A::fail(where + "the rake split lost a contribution");
      }
      if (*rakeShare > 0)
      {
        const auto raked = edge(c.player_id(), std::nullopt, *rakeShare, potIndex);
        if (!raked.value)
        {
          return A::fail(where + raked.error);
        }
        edges.push_back(*raked.value);
      }
      const std::vector<Amount> prizes = split(c.amount().value() - *rakeShare, shares);
      std::uint64_t j                  = 0;
      for (const auto& winner : pot.winners())
      {
        const auto* const prize = boxpp::elementAt(prizes, j++);
        if (!prize || *prize == 0 || winner.player_id() == c.player_id())
        {
          continue;
        }
        const auto won = edge(c.player_id(), winner.player_id(), *prize, potIndex);
        if (!won.value)
        {
          return A::fail(where + won.error);
        }
        edges.push_back(*won.value);
      }
    }
    const auto sum = checked::add(rake, pot.rake().value());
    if (!sum)
    {
      return A::fail("the hand's rake overflows");
    }
    rake = *sum;
    ++potIndex;
  }
  std::map<PlayerId, Amount> net;
  for (const auto& e : edges)
  {
    Amount& from    = net.try_emplace(e.from_player_id(), 0).first->second;
    const auto lost = checked::sub(from, e.amount().value());
    if (!lost)
    {
      return A::fail("a player's net overflows");
    }
    from = *lost;
    if (const auto& winner = e.to_player_id())
    {
      Amount& to     = net.try_emplace(*winner, 0).first->second;
      const auto won = checked::add(to, e.amount().value());
      if (!won)
      {
        return A::fail("a player's net overflows");
      }
      to = *won;
    }
  }
  std::vector<PlayerNet> nets;
  nets.reserve(net.size());
  for (const auto& [player, amount] : net)
  {
    const auto cents = made(Cents::create(amount));
    if (!cents.value)
    {
      return A::fail(cents.error);
    }
    nets.push_back(certain(PlayerNetValidator::create({
                             .player_id = player,
                             .net       = *cents.value,
                           }),
                           "a player's net"));
  }
  const auto total = made(ledger_api::CentsOrZero::create(rake));
  if (!total.value)
  {
    return A::fail("the hand's rake: " + total.error);
  }
  return made(HandAllocationValidator::create({
    .edges = std::move(edges),
    .nets  = std::move(nets),
    .rake  = *total.value,
  }));
}

Result<JournalEntrySpec> handSettled(const HandSettlement& hand) noexcept
{
  using R               = Result<JournalEntrySpec>;
  const auto allocation = allocateHand(hand);
  if (!allocation.value)
  {
    return R::fail(allocation.error);
  }
  const HandAllocation& a = *allocation.value;

  if (a.rake() != hand.reported_rake())
  {
    return R::fail("rake mismatch: allocated " + std::to_string(a.rake().value()) + ", reported " + std::to_string(hand.reported_rake().value()));
  }
  std::map<PlayerId, Amount> reported;
  for (const auto& n : hand.reported_nets())
  {
    if (!reported.emplace(n.player_id(), n.net().value()).second)
    {
      return R::fail("player " + std::to_string(n.player_id().value()) + " reported twice");
    }
  }
  std::map<PlayerId, Amount> allocated;
  for (const auto& n : a.nets())
  {
    allocated.emplace(n.player_id(), n.net().value());
  }
  std::set<PlayerId> players;
  for (const auto& [p, n] : allocated)
  {
    players.insert(p);
  }
  for (const auto& [p, n] : reported)
  {
    players.insert(p);
  }
  for (const PlayerId& p : players)
  {
    const auto mine     = allocated.find(p);
    const auto sent     = reported.find(p);
    const Amount ours   = mine != allocated.end() ? mine->second : 0;
    const Amount theirs = sent != reported.end() ? sent->second : 0;
    if (ours != theirs)
    {
      return R::fail("net mismatch for player " + std::to_string(p.value()) + ": allocated " + std::to_string(ours) + ", reported " + std::to_string(theirs));
    }
  }
  if (a.edges().empty())
  {
    return R::fail("hand moves no money");
  }
  const MoneyConfig& moneyConfig   = hand.money_config();
  const auto rakePointsMoneyConfig = chart::rakePointsMoneyConfig(moneyConfig);
  if (!rakePointsMoneyConfig)
  {
    return R::fail("money type " + ledger_api::toStringStd(moneyConfig.money_type_id()) + " is never raked");
  }

  const std::uint32_t shard             = shardOf(hand.hand_id(), hand.rake_shards());
  const Account rakeAccount             = houseRakeAccount(moneyConfig, shard);
  const Account rakePointsIssuerAccount = houseRakePointsIssuerAccount(*rakePointsMoneyConfig, shard);
  std::vector<TransferLine> transfers;
  std::map<PlayerId, Amount> raked; // who paid how much rake: exact here, so points = rake x 10^6
  for (const auto& e : a.edges())
  {
    // The pot's index is the transfer's group: a u32 is at most 10 digits, always a GroupRef.
    const GroupRef pot        = certain(GroupRef::create(std::to_string(e.pot())), "a pot's group");
    const auto& winner        = e.to_player_id();
    const Account fromAccount = playerInPlayAccount(e.from_player_id(), moneyConfig, hand.table_id());
    const Account toAccount   = winner ? playerInPlayAccount(*winner, moneyConfig, hand.table_id()) : rakeAccount;
    transfers.push_back(transfer(fromAccount, toAccount, e.amount(), pot));
    if (!winner)
    {
      Amount& sum     = raked.try_emplace(e.from_player_id(), 0).first->second;
      const auto paid = checked::add(sum, e.amount().value());
      if (!paid)
      {
        return R::fail("a player's rake overflows");
      }
      sum = *paid;
    }
  }
  for (const auto& [player, amount] : raked)
  {
    const auto points = checked::mul(amount, chart::kRakePointsPerMinor);
    if (!points)
    {
      return R::fail("the rake of player " + std::to_string(player.value()) + " is too large to count in points");
    }
    const auto line = transfer(rakePointsIssuerAccount, playerRakePointsAccount(player, *rakePointsMoneyConfig), *points);
    if (!line.value)
    {
      return R::fail(line.error);
    }
    transfers.push_back(*line.value);
  }
  const auto idempotencyKey = made(IdempotencyKey::create("hand:" + hand.table_id().value() + ":" + hand.hand_id().value()));
  if (!idempotencyKey.value)
  {
    return R::fail(idempotencyKey.error);
  }
  return spec({
    .template_id      = JournalTemplate::PokerHandSettled,
    .template_version = chart::version1(),
    .reason_id        = hand.reason_id(),
    .idempotency_key  = *idempotencyKey.value,
    .links            = {gameSessionLink(hand.table_id()), gameRoundLink(hand.hand_id())},
    .transfers        = std::move(transfers),
  });
}

} // namespace ledger::templates::poker
