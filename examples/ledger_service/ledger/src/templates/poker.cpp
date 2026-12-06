#include "ledger/templates/chart.h"
#include "ledger/templates/poker.h"

#include <algorithm>
#include <map>
#include <numeric>
#include <set>
#include <stdexcept>

namespace ledger::templates::poker
{

using namespace chart;

namespace
{

AccountKey available(OwnerId p, Unit u)
{
  return playerKey(acct::PlayerAvailable, p, u);
}
AccountKey inPlay(OwnerId p, Unit u, const std::string& table)
{
  return playerKey(acct::PlayerInPlay, p, u, table);
}
AccountKey inWaitlist(OwnerId p, Unit u, const std::string& entry)
{
  return playerKey(acct::PlayerInWaitlist, p, u, entry);
}

// Moves the whole balance of `from` to `to` and closes `from`.
void drainAndClose(JournalEntrySpec& s, const AccountKey& from, const AccountKey& to, const char* what)
{
  s.reads        = { from, to };
  s.closeAfter   = { from };
  s.plannerInput = from.toString() + "->" + to.toString();
  s.planner      = [from, to, what](const BalanceView& v)
  {
    if (!v.isOpen(from))
      return Plan::rejected(std::string(what) + ": already closed");
    Plan p;
    p.transfers.push_back(TransferSpec{ from, to, v.balance(from), std::nullopt });
    return p;
  };
}

// Largest-remainder split of `total` by `weights`; ties go to the lower index.
std::vector<Amount> split(Amount total, const std::vector<Amount>& weights)
{
  __int128 w = 0;
  for (auto x : weights)
    w += x;
  std::vector<Amount> out(weights.size());
  std::vector<std::pair<__int128, std::size_t>> rem;
  Amount given = 0;
  for (std::size_t i = 0; i < weights.size(); ++i)
  {
    __int128 num = static_cast<__int128>(total) * weights[i];
    out[i]       = static_cast<Amount>(num / w);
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
    out[rem[static_cast<std::size_t>(k)].second] += 1;
  return out;
}

} // namespace

JournalEntrySpec waitlistReserve(const Meta& meta, OwnerId player, Unit unit, const std::string& entryId, Amount amount, std::string idempotencyKey)
{
  auto s           = makeSpec(tpl::WaitlistReserve, meta);
  s.idempotencyKey = std::move(idempotencyKey);
  s.transfers.push_back(TransferSpec{ available(player, unit), inWaitlist(player, unit, entryId), amount, std::nullopt });
  return s;
}

JournalEntrySpec waitlistReturn(const Meta& meta, OwnerId player, Unit unit, const std::string& entryId, std::string idempotencyKey)
{
  auto s           = makeSpec(tpl::WaitlistReturn, meta);
  s.idempotencyKey = std::move(idempotencyKey);
  drainAndClose(s, inWaitlist(player, unit, entryId), available(player, unit), "waitlist entry");
  return s;
}

JournalEntrySpec buyIn(const Meta& meta, OwnerId player, Unit unit, const std::string& tableId, Amount amount, std::string idempotencyKey)
{
  auto s           = makeSpec(tpl::BuyIn, meta);
  s.idempotencyKey = std::move(idempotencyKey);
  s.links.push_back(Link{ link::GameSession, tableId });
  s.transfers.push_back(TransferSpec{ available(player, unit), inPlay(player, unit, tableId), amount, std::nullopt });
  return s;
}

JournalEntrySpec
buyInFromWaitlist(const Meta& meta, OwnerId player, Unit unit, const std::string& entryId, const std::string& tableId, std::string idempotencyKey)
{
  auto s           = makeSpec(tpl::BuyIn, meta);
  s.idempotencyKey = std::move(idempotencyKey);
  s.links.push_back(Link{ link::GameSession, tableId });
  drainAndClose(s, inWaitlist(player, unit, entryId), inPlay(player, unit, tableId), "waitlist entry");
  return s;
}

JournalEntrySpec seatFromWaitlist(const Meta& meta, const SeatArgs& a)
{
  auto s           = makeSpec(tpl::BuyIn, meta);
  s.idempotencyKey = a.idempotencyKey;
  s.links.push_back(Link{ link::GameSession, a.tableId });
  const AccountKey entry = inWaitlist(a.player, a.unit, a.entryId);
  const AccountKey table = inPlay(a.player, a.unit, a.tableId);
  const AccountKey avail = available(a.player, a.unit);
  s.reads                = { entry, table, avail };
  s.closeAfter           = { entry };
  s.plannerInput         = std::to_string(a.amount);
  s.planner              = [a, entry, table, avail](const BalanceView& v)
  {
    if (!v.isOpen(entry))
      return Plan::rejected("waitlist entry: already closed");
    const Amount held = v.balance(entry);
    const Amount used = std::min(held, a.amount);
    Plan p;
    p.transfers.push_back(TransferSpec{ entry, table, used, std::nullopt });
    p.transfers.push_back(TransferSpec{ entry, avail, held - used, std::nullopt });
    p.transfers.push_back(TransferSpec{ avail, table, a.amount - used, std::nullopt });
    return p;
  };
  return s;
}

JournalEntrySpec cashout(const Meta& meta, OwnerId player, Unit unit, const std::string& tableId, std::string idempotencyKey)
{
  auto s           = makeSpec(tpl::Cashout, meta);
  s.idempotencyKey = std::move(idempotencyKey);
  s.links.push_back(Link{ link::GameSession, tableId });
  drainAndClose(s, inPlay(player, unit, tableId), available(player, unit), "table");
  return s;
}

JournalEntrySpec cashoutAmount(const Meta& meta, OwnerId player, Unit unit, const std::string& tableId, Amount amount, std::string idempotencyKey)
{
  auto s           = makeSpec(tpl::Cashout, meta);
  s.idempotencyKey = std::move(idempotencyKey);
  s.links.push_back(Link{ link::GameSession, tableId });
  const AccountKey table = inPlay(player, unit, tableId);
  s.transfers.push_back(TransferSpec{ table, available(player, unit), amount, std::nullopt });
  s.reads        = { table };
  s.plannerInput = "close-if-empty";
  s.planner      = [table, amount](const BalanceView& v)
  {
    Plan p;
    if (v.balance(table) == amount) // the planner sees the balance before this entry
      p.closeAfter.push_back(table);
    return p;
  };
  return s;
}

JournalEntrySpec maintenanceRestore(const Meta& meta, const AccountKey& hanging, const std::string& restoreRunId)
{
  if (hanging.type != acct::PlayerInPlay && hanging.type != acct::PlayerInWaitlist)
  {
    throw std::invalid_argument("maintenance restore only returns in-play or waitlist money");
  }
  auto s           = makeSpec(tpl::MaintenanceRestore, meta);
  s.idempotencyKey = "restore:" + restoreRunId + ":" + hanging.toString();
  s.links.push_back(Link{ link::RestoreRun, restoreRunId });
  drainAndClose(s, hanging, available(hanging.owner, hanging.unit), "hanging money");
  return s;
}

JournalEntrySpec
rakeback(const Meta& meta, OwnerId player, Unit unit, Amount amount, std::string idempotencyKey, const std::optional<std::string>& tableId)
{
  auto s           = makeSpec(tpl::Rakeback, meta);
  s.idempotencyKey = std::move(idempotencyKey);
  const AccountKey to = tableId ? inPlay(player, unit, *tableId) : available(player, unit);
  if (tableId)
    s.links.push_back(Link{ link::GameSession, *tableId });
  s.transfers.push_back(TransferSpec{ houseKey(acct::HouseRakebackExpense, unit), to, amount, std::nullopt });
  return s;
}

Result<HandAllocation> allocateHand(const HandSettlementArgs& args)
{
  using R = Result<HandAllocation>;
  if (args.pots.empty())
    return R::fail("hand has no pots");
  HandAllocation out;
  for (std::size_t potIndex = 0; potIndex < args.pots.size(); ++potIndex)
  {
    const Pot& pot          = args.pots[potIndex];
    const std::string where = "pot " + std::to_string(potIndex) + ": ";
    if (pot.contributions.empty())
      return R::fail(where + "no contributions");
    if (pot.winners.empty())
      return R::fail(where + "no winners");
    std::set<OwnerId> seen;
    std::vector<Amount> contrib;
    Amount total = 0;
    for (const auto& c : pot.contributions)
    {
      if (c.amount <= 0)
        return R::fail(where + "contribution must be > 0");
      if (!seen.insert(c.player).second)
        return R::fail(where + "player contributes twice");
      contrib.push_back(c.amount);
      total += c.amount;
    }
    if (pot.rake < 0 || pot.rake > total)
      return R::fail(where + "rake must be within the pot");
    std::set<OwnerId> winnersSeen;
    std::vector<Amount> shares;
    for (const auto& w : pot.winners)
    {
      if (w.share == 0)
        return R::fail(where + "winner share must be > 0");
      if (!winnersSeen.insert(w.player).second)
        return R::fail(where + "winner listed twice");
      shares.push_back(w.share);
    }

    std::vector<Amount> rakeShares = split(pot.rake, contrib);
    for (std::size_t i = 0; i < pot.contributions.size(); ++i)
    {
      const auto& c = pot.contributions[i];
      if (rakeShares[i] > 0)
        out.edges.push_back({ c.player, std::nullopt, rakeShares[i], potIndex });
      std::vector<Amount> prizes = split(c.amount - rakeShares[i], shares);
      for (std::size_t j = 0; j < pot.winners.size(); ++j)
      {
        if (prizes[j] == 0 || pot.winners[j].player == c.player)
          continue;
        out.edges.push_back({ c.player, pot.winners[j].player, prizes[j], potIndex });
      }
    }
    out.rake += pot.rake;
  }
  for (const auto& e : out.edges)
  {
    out.net[e.fromPlayer] -= e.amount;
    if (e.toPlayer)
      out.net[*e.toPlayer] += e.amount;
  }
  return R{ out, {} };
}

Result<JournalEntrySpec> settleHand(const Meta& meta, const HandSettlementArgs& args)
{
  using R    = Result<JournalEntrySpec>;
  auto alloc = allocateHand(args);
  if (!alloc.ok())
    return R::fail(alloc.error);
  const HandAllocation& a = *alloc.value;

  if (a.rake != args.reportedRake)
  {
    return R::fail("rake mismatch: allocated " + std::to_string(a.rake) + ", reported " + std::to_string(args.reportedRake));
  }
  std::set<OwnerId> players;
  for (const auto& [p, n] : a.net)
    players.insert(p);
  for (const auto& [p, n] : args.reportedNet)
    players.insert(p);
  for (OwnerId p : players)
  {
    Amount mine     = a.net.count(p) ? a.net.at(p) : 0;
    Amount reported = args.reportedNet.count(p) ? args.reportedNet.at(p) : 0;
    if (mine != reported)
    {
      return R::fail("net mismatch for player " + std::to_string(p) + ": allocated " + std::to_string(mine) + ", reported " + std::to_string(reported));
    }
  }
  if (a.edges.empty())
    return R::fail("hand moves no money");

  auto s           = makeSpec(tpl::HandSettlement, meta);
  s.idempotencyKey = "hand:" + args.tableId + ":" + args.handId;
  s.links.push_back(Link{ link::GameSession, args.tableId });
  s.links.push_back(Link{ link::GameRound, args.handId });
  const auto shard          = shardOf(args.handId, args.rakeShards);
  const AccountKey rake     = houseKey(acct::HouseRake, args.unit, shard);
  const Unit pointsUnit     = rakePointsUnit(args.unit);
  const AccountKey issuer   = houseKey(acct::RakePointsIssuer, pointsUnit, shard);
  std::map<OwnerId, Amount> raked; // who paid how much rake: exact here, so points = rake x 10^6
  for (const auto& e : a.edges)
  {
    AccountKey to = e.toPlayer ? inPlay(*e.toPlayer, args.unit, args.tableId) : rake;
    s.transfers.push_back(TransferSpec{ inPlay(e.fromPlayer, args.unit, args.tableId), to, e.amount, std::to_string(e.pot) });
    if (!e.toPlayer)
      raked[e.fromPlayer] += e.amount;
  }
  for (const auto& [player, amount] : raked)
    s.transfers.push_back(TransferSpec{ issuer, playerKey(acct::PlayerRakePoints, player, pointsUnit), amount * kRakePointsPerMinor, std::nullopt });
  return R{ std::move(s), {} };
}

std::vector<Amount> rakePoints(Amount rake, const std::vector<NetResult>& players)
{
  std::vector<Amount> points(players.size(), 0);
  __int128 weights = 0;
  for (const auto& p : players)
    weights += p.participation;
  if (rake <= 0 || weights <= 0)
    return points;
  const __int128 total = static_cast<__int128>(rake) * chart::kRakePointsPerMinor;
  __int128 given       = 0;
  std::vector<std::pair<__int128, std::size_t>> remainders; // (remainder, index)
  for (std::size_t i = 0; i < players.size(); ++i)
  {
    const __int128 share = total * players[i].participation;
    points[i]            = static_cast<Amount>(share / weights);
    given += points[i];
    remainders.emplace_back(share % weights, i);
  }
  std::stable_sort(remainders.begin(), remainders.end(), [](const auto& l, const auto& r) { return l.first > r.first; });
  for (std::size_t k = 0; given < total; ++k, ++given)
    ++points[remainders[k].second];
  return points;
}

Result<JournalEntrySpec> settleHandFromNets(const Meta& meta, const NetSettlementArgs& args)
{
  using R = Result<JournalEntrySpec>;
  if (args.players.empty())
    return R::fail("hand has no players");
  if (args.rake < 0)
    return R::fail("rake is negative");
  std::set<OwnerId> seen;
  Amount sum = 0, weights = 0;
  for (const auto& p : args.players)
  {
    if (!seen.insert(p.player).second)
      return R::fail("player " + std::to_string(p.player) + " listed twice");
    if (p.participation < 0)
      return R::fail("participation of player " + std::to_string(p.player) + " is negative");
    sum += p.net;
    weights += p.participation;
  }
  if (sum + args.rake != 0)
    return R::fail("results don't balance the rake: they sum to " + std::to_string(sum) + ", rake is " + std::to_string(args.rake));
  if (args.rake > 0 && weights == 0)
    return R::fail("the hand has rake but no participation");

  auto s           = makeSpec(tpl::HandSettlementNet, meta);
  s.idempotencyKey = "hand:" + args.tableId + ":" + args.handId;
  s.links.push_back(Link{ link::GameSession, args.tableId });
  s.links.push_back(Link{ link::GameRound, args.handId });
  const auto shard      = shardOf(args.handId, args.rakeShards);
  const AccountKey rake = houseKey(acct::HouseRake, args.unit, shard);

  // Losers pay the winners, then the rake: the rake is the last "winner", so no table account
  // dips below zero inside the entry and the house takes exactly what the pots were raked.
  std::vector<std::pair<OwnerId, Amount>> losers;
  std::vector<std::pair<std::optional<OwnerId>, Amount>> winners;
  for (const auto& p : args.players)
  {
    if (p.net < 0)
      losers.emplace_back(p.player, -p.net);
    else if (p.net > 0)
      winners.emplace_back(p.player, p.net);
  }
  if (args.rake > 0)
    winners.emplace_back(std::nullopt, args.rake);
  std::size_t w = 0;
  for (auto& [loser, owes] : losers)
  {
    while (owes > 0)
    {
      auto& [winner, due] = winners[w];
      const Amount moved  = std::min(owes, due);
      s.transfers.push_back(
        TransferSpec{ inPlay(loser, args.unit, args.tableId), winner ? inPlay(*winner, args.unit, args.tableId) : rake, moved, std::nullopt });
      owes -= moved;
      due -= moved;
      if (due == 0)
        ++w;
    }
  }

  // Participation rake, exact, in points.
  const Unit pointsUnit = rakePointsUnit(args.unit);
  const auto points = rakePoints(args.rake, args.players);
  for (std::size_t i = 0; i < args.players.size(); ++i)
  {
    if (points[i] > 0)
      s.transfers.push_back(TransferSpec{
        houseKey(acct::RakePointsIssuer, pointsUnit, shard), playerKey(acct::PlayerRakePoints, args.players[i].player, pointsUnit), points[i], std::nullopt });
  }
  if (s.transfers.empty())
    return R::fail("hand moves no money");

  // Finalization: a player who left closes their table account when the hand empties it.
  std::vector<std::pair<AccountKey, Amount>> leaving;
  for (const auto& p : args.players)
  {
    if (!p.leftTable)
      continue;
    leaving.emplace_back(inPlay(p.player, args.unit, args.tableId), p.net);
    s.reads.push_back(leaving.back().first);
    s.plannerInput += std::to_string(p.player) + ";";
  }
  if (!leaving.empty())
  {
    s.planner = [leaving](const BalanceView& v)
    {
      Plan p;
      for (const auto& [key, net] : leaving)
      {
        if (v.isOpen(key) && v.balance(key) + net == 0)
          p.closeAfter.push_back(key);
      }
      return p;
    };
  }
  return R{ std::move(s), {} };
}

} // namespace ledger::templates::poker
