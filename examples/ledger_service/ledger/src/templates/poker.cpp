#include "ledger/templates/poker.h"

#include "ledger/core/checked.h"
#include "ledger/templates/chart.h"

#include <algorithm>
#include <limits>
#include <map>
#include <set>

namespace ledger::templates::poker
{

using namespace chart;

namespace
{

AccountKey available(OwnerId p, Unit u)
{
  return playerKey(AccountType::PlayerAvailable, p, u);
}

AccountKey inPlay(OwnerId p, Unit u, const std::string& table)
{
  return playerKey(AccountType::PlayerInPlay, p, u, table);
}

AccountKey inWaitlist(OwnerId p, Unit u, const std::string& entry)
{
  return playerKey(AccountType::PlayerInWaitlist, p, u, entry);
}

TransferSpec move(const AccountKey& from, const AccountKey& to, Amount amount, std::optional<std::string> groupRef = std::nullopt)
{
  return TransferSpec{
    .from     = from,
    .to       = to,
    .amount   = amount,
    .groupRef = std::move(groupRef),
  };
}

Link session(const std::string& tableId)
{
  return Link{
    .type = LinkType::GameSession,
    .ref  = tableId,
  };
}

// `body` that moves the whole balance of `from` to `to` and closes `from`.
JournalEntrySpec drainAndClose(JournalEntrySpec body, const AccountKey& from, const AccountKey& to, const char* what)
{
  body.reads        = {from, to};
  body.closeAfter   = {from};
  body.plannerInput = from.toString() + "->" + to.toString();
  body.planner      = [from, to, what](const BalanceView& v)
  {
    return v.isOpen(from) ? Plan{.transfers = {move(from, to, v.balance(from))}} : Plan::rejected(std::string(what) + ": already closed");
  };
  return body;
}

// Largest-remainder split of `total` by `weights`; ties go to the lower index.
std::vector<Amount> split(Amount total, const std::vector<Amount>& weights)
{
  __int128 w = 0;
  for (const auto x : weights)
  {
    w += x;
  }
  std::vector<Amount> out(weights.size());
  std::vector<std::pair<__int128, std::uint64_t>> rem;
  Amount given = 0;
  for (std::uint64_t i = 0; i < weights.size(); ++i)
  {
    const __int128 num = static_cast<__int128>(total) * weights[i];
    out[i]             = static_cast<Amount>(num / w);
    given += out[i];
    rem.emplace_back(num % w, i);
  }
  std::stable_sort(rem.begin(),
                   rem.end(),
                   [](const auto& a, const auto& b)
                   {
                     return a.first > b.first;
                   });
  for (Amount k = 0; k < total - given; ++k)
  {
    out[rem[static_cast<std::uint64_t>(k)].second] += 1;
  }
  return out;
}

} // namespace

JournalEntrySpec waitlistReserved(const Meta& meta, OwnerId player, const std::string& entryId, const Funds& funds, std::string idempotencyKey)
{
  return spec(JournalTemplate::PokerWaitlistReserved,
              meta,
              {
                .idempotencyKey = std::move(idempotencyKey),
                .transfers      = {move(available(player, funds.unit), inWaitlist(player, funds.unit, entryId), funds.amount)},
              });
}

JournalEntrySpec waitlistReturned(const Meta& meta, OwnerId player, Unit unit, const std::string& entryId, std::string idempotencyKey)
{
  return spec(JournalTemplate::PokerWaitlistReturned,
              meta,
              drainAndClose({.idempotencyKey = std::move(idempotencyKey)}, inWaitlist(player, unit, entryId), available(player, unit), "waitlist entry"));
}

JournalEntrySpec boughtIn(const Meta& meta, OwnerId player, const std::string& tableId, const Funds& funds, std::string idempotencyKey)
{
  return spec(JournalTemplate::PokerBoughtIn,
              meta,
              {
                .idempotencyKey = std::move(idempotencyKey),
                .links          = {session(tableId)},
                .transfers      = {move(available(player, funds.unit), inPlay(player, funds.unit, tableId), funds.amount)},
              });
}

JournalEntrySpec boughtIn(const Meta& meta, OwnerId player, Unit unit, const std::string& entryId, const std::string& tableId, std::string idempotencyKey)
{
  return spec(JournalTemplate::PokerBoughtIn,
              meta,
              drainAndClose(
                {
                  .idempotencyKey = std::move(idempotencyKey),
                  .links          = {session(tableId)},
                },
                inWaitlist(player, unit, entryId),
                inPlay(player, unit, tableId),
                "waitlist entry"));
}

JournalEntrySpec boughtIn(const Meta& meta, const SeatArgs& a)
{
  const AccountKey entry = inWaitlist(a.player, a.funds.unit, a.entryId);
  const AccountKey table = inPlay(a.player, a.funds.unit, a.tableId);
  const AccountKey avail = available(a.player, a.funds.unit);
  return spec(JournalTemplate::PokerBoughtIn,
              meta,
              {
                .idempotencyKey = a.idempotencyKey,
                .links          = {session(a.tableId)},
                .reads          = {entry, table, avail},
                .planner =
                  [a, entry, table, avail](const BalanceView& v)
                {
                  if (!v.isOpen(entry))
                  {
                    return Plan::rejected("waitlist entry: already closed");
                  }
                  const Amount held = v.balance(entry);
                  const Amount used = std::min(held, a.funds.amount);
                  return Plan{.transfers = {move(entry, table, used), move(entry, avail, held - used), move(avail, table, a.funds.amount - used)}};
                },
                .plannerInput = std::to_string(a.funds.amount),
                .closeAfter   = {entry},
              });
}

JournalEntrySpec cashedOut(const Meta& meta, OwnerId player, Unit unit, const std::string& tableId, std::string idempotencyKey)
{
  return spec(JournalTemplate::PokerCashedOut,
              meta,
              drainAndClose(
                {
                  .idempotencyKey = std::move(idempotencyKey),
                  .links          = {session(tableId)},
                },
                inPlay(player, unit, tableId),
                available(player, unit),
                "table"));
}

JournalEntrySpec cashedOut(const Meta& meta, OwnerId player, const std::string& tableId, const Funds& funds, std::string idempotencyKey)
{
  const AccountKey table = inPlay(player, funds.unit, tableId);
  const Amount amount    = funds.amount;
  return spec(JournalTemplate::PokerCashedOut,
              meta,
              {
                .idempotencyKey = std::move(idempotencyKey),
                .links          = {session(tableId)},
                .transfers      = {move(table, available(player, funds.unit), amount)},
                .reads          = {table},
                // The planner sees the balance before this entry: taking all of it closes the table.
                .planner =
                  [table, amount](const BalanceView& v)
                {
                  return v.balance(table) == amount ? Plan{.closeAfter = {table}} : Plan{};
                },
                .plannerInput = "close-if-empty",
              });
}

Result<JournalEntrySpec> restored(const Meta& meta, const AccountKey& hanging, const std::string& restoreRunId)
{
  if (hanging.type != AccountType::PlayerInPlay && hanging.type != AccountType::PlayerInWaitlist)
  {
    return Result<JournalEntrySpec>::fail("maintenance restore only returns in-play or waitlist money");
  }
  return Result<JournalEntrySpec>::of(spec(JournalTemplate::PokerRestored,
                                           meta,
                                           drainAndClose(
                                             {
                                               .idempotencyKey = "restore:" + restoreRunId + ":" + hanging.toString(),
                                               .links          = {Link{
                                                          .type = LinkType::RestoreRun,
                                                          .ref  = restoreRunId,
                                               }},
                                             },
                                             hanging,
                                             available(hanging.owner, hanging.unit),
                                             "hanging money")));
}

JournalEntrySpec rakebackPaid(const Meta& meta, OwnerId player, const Funds& funds, std::string idempotencyKey, const std::optional<std::string>& tableId)
{
  const Unit unit = funds.unit;
  return spec(
    JournalTemplate::PokerRakebackPaid,
    meta,
    {
      .idempotencyKey = std::move(idempotencyKey),
      .links          = tableId ? std::vector<Link>{session(*tableId)} : std::vector<Link>{},
      .transfers = {move(houseKey(AccountType::HouseRakebackExpense, unit), tableId ? inPlay(player, unit, *tableId) : available(player, unit), funds.amount)},
    });
}

Result<HandAllocation> allocateHand(const HandSettlementArgs& args)
{
  using R = Result<HandAllocation>;
  if (args.pots.empty())
  {
    return R::fail("hand has no pots");
  }
  HandAllocation out;
  for (std::uint64_t potIndex = 0; potIndex < args.pots.size(); ++potIndex)
  {
    const Pot& pot          = args.pots[potIndex];
    const std::string where = "pot " + std::to_string(potIndex) + ": ";
    if (pot.contributions.empty())
    {
      return R::fail(where + "no contributions");
    }
    if (pot.winners.empty())
    {
      return R::fail(where + "no winners");
    }
    std::set<OwnerId> seen;
    std::vector<Amount> contrib;
    Amount total = 0;
    for (const auto& c : pot.contributions)
    {
      if (c.amount <= 0)
      {
        return R::fail(where + "contribution must be > 0");
      }
      if (!seen.insert(c.player).second)
      {
        return R::fail(where + "player contributes twice");
      }
      contrib.push_back(c.amount);
      const auto sum = checked::add(total, c.amount);
      if (!sum)
      {
        return R::fail(where + "contributions overflow");
      }
      total = *sum;
    }
    if (pot.rake < 0 || pot.rake > total)
    {
      return R::fail(where + "rake must be within the pot");
    }
    std::set<OwnerId> winnersSeen;
    std::vector<Amount> shares;
    for (const auto& w : pot.winners)
    {
      if (w.share == 0)
      {
        return R::fail(where + "winner share must be > 0");
      }
      if (!winnersSeen.insert(w.player).second)
      {
        return R::fail(where + "winner listed twice");
      }
      shares.push_back(w.share);
    }

    const std::vector<Amount> rakeShares = split(pot.rake, contrib);
    for (std::uint64_t i = 0; i < pot.contributions.size(); ++i)
    {
      const auto& c = pot.contributions[i];
      if (rakeShares[i] > 0)
      {
        out.edges.push_back({c.player, std::nullopt, rakeShares[i], potIndex});
      }
      const std::vector<Amount> prizes = split(c.amount - rakeShares[i], shares);
      for (std::uint64_t j = 0; j < pot.winners.size(); ++j)
      {
        if (prizes[j] == 0 || pot.winners[j].player == c.player)
        {
          continue;
        }
        out.edges.push_back({c.player, pot.winners[j].player, prizes[j], potIndex});
      }
    }
    const auto rake = checked::add(out.rake, pot.rake);
    if (!rake)
    {
      return R::fail("the hand's rake overflows");
    }
    out.rake = *rake;
  }
  for (const auto& e : out.edges)
  {
    const auto lost = checked::sub(out.net[e.fromPlayer], e.amount);
    const auto won  = e.toPlayer ? checked::add(out.net[*e.toPlayer], e.amount) : std::optional<Amount>(0);
    if (!lost || !won)
    {
      return R::fail("a player's net overflows");
    }
    out.net[e.fromPlayer] = *lost;
    if (e.toPlayer)
    {
      out.net[*e.toPlayer] = *won;
    }
  }
  return R::of(std::move(out));
}

Result<JournalEntrySpec> handSettled(const Meta& meta, const HandSettlementArgs& args)
{
  using R          = Result<JournalEntrySpec>;
  const auto alloc = allocateHand(args);
  if (!alloc.ok())
  {
    return R::fail(alloc.error);
  }
  const HandAllocation& a = *alloc.value;

  if (a.rake != args.reportedRake)
  {
    return R::fail("rake mismatch: allocated " + std::to_string(a.rake) + ", reported " + std::to_string(args.reportedRake));
  }
  std::set<OwnerId> players;
  for (const auto& [p, n] : a.net)
  {
    players.insert(p);
  }
  for (const auto& [p, n] : args.reportedNet)
  {
    players.insert(p);
  }
  for (const OwnerId p : players)
  {
    const Amount mine     = a.net.count(p) ? a.net.at(p) : 0;
    const Amount reported = args.reportedNet.count(p) ? args.reportedNet.at(p) : 0;
    if (mine != reported)
    {
      return R::fail("net mismatch for player " + std::to_string(p) + ": allocated " + std::to_string(mine) + ", reported " + std::to_string(reported));
    }
  }
  if (a.edges.empty())
  {
    return R::fail("hand moves no money");
  }
  const auto pointsUnit = rakePointsUnit(args.unit);
  if (!pointsUnit)
  {
    return R::fail("money type " + ledger_api::toStringStd(args.unit.moneyType) + " is never raked");
  }

  const auto shard        = shardOf(args.handId, args.rakeShards);
  const AccountKey rake   = houseKey(AccountType::HouseRake, args.unit, shard);
  const AccountKey issuer = houseKey(AccountType::HouseRakePointsIssuer, *pointsUnit, shard);
  std::vector<TransferSpec> transfers;
  std::map<OwnerId, Amount> raked; // who paid how much rake: exact here, so points = rake x 10^6
  for (const auto& e : a.edges)
  {
    transfers.push_back(
      move(inPlay(e.fromPlayer, args.unit, args.tableId), e.toPlayer ? inPlay(*e.toPlayer, args.unit, args.tableId) : rake, e.amount, std::to_string(e.pot)));
    if (!e.toPlayer)
    {
      const auto paid = checked::add(raked[e.fromPlayer], e.amount);
      if (!paid)
      {
        return R::fail("a player's rake overflows");
      }
      raked[e.fromPlayer] = *paid;
    }
  }
  for (const auto& [player, amount] : raked)
  {
    const auto points = checked::mul(amount, kRakePointsPerMinor);
    if (!points)
    {
      return R::fail("the rake of player " + std::to_string(player) + " is too large to count in points");
    }
    transfers.push_back(move(issuer, playerKey(AccountType::PlayerRakePoints, player, *pointsUnit), *points));
  }
  return R::of(spec(JournalTemplate::PokerHandSettled,
                    meta,
                    {
                      .idempotencyKey = "hand:" + args.tableId + ":" + args.handId,
                      .links          = {session(args.tableId),
                                         Link{
                                           .type = LinkType::GameRound,
                                           .ref  = args.handId,
                                }},
                      .transfers      = std::move(transfers),
                    }));
}

std::vector<Amount> rakePoints(Amount rake, const std::vector<NetResult>& players)
{
  std::vector<Amount> points(players.size(), 0);
  __int128 weights = 0;
  for (const auto& p : players)
  {
    weights += p.participation;
  }
  if (rake <= 0 || weights <= 0)
  {
    return points;
  }
  const __int128 total = static_cast<__int128>(rake) * chart::kRakePointsPerMinor;
  __int128 given       = 0;
  std::vector<std::pair<__int128, std::uint64_t>> remainders; // (remainder, index)
  for (std::uint64_t i = 0; i < players.size(); ++i)
  {
    const __int128 share = total * players[i].participation;
    points[i]            = static_cast<Amount>(share / weights);
    given += points[i];
    remainders.emplace_back(share % weights, i);
  }
  std::stable_sort(remainders.begin(),
                   remainders.end(),
                   [](const auto& l, const auto& r)
                   {
                     return l.first > r.first;
                   });
  for (std::uint64_t k = 0; given < total; ++k, ++given)
  {
    ++points[remainders[k].second];
  }
  return points;
}

Result<JournalEntrySpec> handNetsSettled(const Meta& meta, const NetSettlementArgs& args)
{
  using R = Result<JournalEntrySpec>;
  if (args.players.empty())
  {
    return R::fail("hand has no players");
  }
  const Unit unit         = args.rake.unit;
  const Amount rakeAmount = args.rake.amount;
  if (rakeAmount < 0)
  {
    return R::fail("rake is negative");
  }
  std::set<OwnerId> seen;
  Amount sum     = 0;
  Amount weights = 0;
  for (const auto& p : args.players)
  {
    if (!seen.insert(p.player).second)
    {
      return R::fail("player " + std::to_string(p.player) + " listed twice");
    }
    if (p.net.unit != unit)
    {
      return R::fail("the net of player " + std::to_string(p.player) + " isn't in the rake's money type and currency");
    }
    if (p.participation < 0)
    {
      return R::fail("participation of player " + std::to_string(p.player) + " is negative");
    }
    const auto nextSum     = checked::add(sum, p.net.amount);
    const auto nextWeights = checked::add(weights, p.participation);
    if (!nextSum || !nextWeights || !checked::neg(p.net.amount))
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
  const auto pointsUnit = rakePointsUnit(unit);
  if (rakeAmount > 0 && !pointsUnit)
  {
    return R::fail("money type " + ledger_api::toStringStd(unit.moneyType) + " is never raked");
  }

  const auto shard      = shardOf(args.handId, args.rakeShards);
  const AccountKey rake = houseKey(AccountType::HouseRake, unit, shard);

  // Losers pay the winners, then the rake: the rake is the last "winner", so no table account
  // dips below zero inside the entry and the house takes exactly what the pots were raked.
  std::vector<std::pair<OwnerId, Amount>> losers;
  std::vector<std::pair<std::optional<OwnerId>, Amount>> winners;
  for (const auto& p : args.players)
  {
    if (p.net.amount < 0)
    {
      losers.emplace_back(p.player, -p.net.amount);
    }
    else if (p.net.amount > 0)
    {
      winners.emplace_back(p.player, p.net.amount);
    }
  }
  if (rakeAmount > 0)
  {
    winners.emplace_back(std::nullopt, rakeAmount);
  }
  std::vector<TransferSpec> transfers;
  std::uint64_t w = 0;
  for (auto& [loser, owes] : losers)
  {
    while (owes > 0)
    {
      auto& [winner, due] = winners[w];
      const Amount moved  = std::min(owes, due);
      transfers.push_back(move(inPlay(loser, unit, args.tableId), winner ? inPlay(*winner, unit, args.tableId) : rake, moved));
      owes -= moved;
      due -= moved;
      if (due == 0)
      {
        ++w;
      }
    }
  }

  // Participation rake, exact, in points.
  const auto points = rakePoints(rakeAmount, args.players);
  for (std::uint64_t i = 0; i < args.players.size(); ++i)
  {
    if (points[i] > 0)
    {
      transfers.push_back(move(houseKey(AccountType::HouseRakePointsIssuer, *pointsUnit, shard),
                               playerKey(AccountType::PlayerRakePoints, args.players[i].player, *pointsUnit),
                               points[i]));
    }
  }
  if (transfers.empty())
  {
    return R::fail("hand moves no money");
  }

  // Finalization: a player who left closes their table account when the hand empties it.
  std::vector<std::pair<AccountKey, Amount>> leaving;
  std::vector<AccountKey> reads;
  std::string plannerInput;
  for (const auto& p : args.players)
  {
    if (!p.leftTable)
    {
      continue;
    }
    leaving.emplace_back(inPlay(p.player, unit, args.tableId), p.net.amount);
    reads.push_back(leaving.back().first);
    plannerInput += std::to_string(p.player) + ";";
  }
  const auto closeLeavers = [leaving](const BalanceView& v)
  {
    std::vector<AccountKey> close;
    for (const auto& [key, net] : leaving)
    {
      if (v.isOpen(key) && checked::add(v.balance(key), net) == std::optional<Amount>(0))
      {
        close.push_back(key);
      }
    }
    return Plan{.closeAfter = std::move(close)};
  };
  return R::of(spec(JournalTemplate::PokerHandNetsSettled,
                    meta,
                    {
                      .idempotencyKey = "hand:" + args.tableId + ":" + args.handId,
                      .links          = {session(args.tableId),
                                         Link{
                                           .type = LinkType::GameRound,
                                           .ref  = args.handId,
                                }},
                      .transfers      = std::move(transfers),
                      .reads          = std::move(reads),
                      .planner        = leaving.empty() ? Planner{} : Planner{closeLeavers},
                      .plannerInput   = std::move(plannerInput),
                    }));
}

} // namespace ledger::templates::poker
