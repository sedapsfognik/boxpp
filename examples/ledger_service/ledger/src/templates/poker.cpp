#include "ledger/templates/poker.h"

#include "ledger/core/checked.h"
#include "ledger/templates/chart.h"
#include "ledger/templates/requests.h"

#include <algorithm>
#include <limits>
#include <map>
#include <set>

#include <boxpp/safe.hpp>

namespace ledger::templates::poker
{

using namespace chart;

namespace
{

AccountKey available(OwnerId p, Unit u) noexcept
{
  return playerKey(AccountType::PlayerAvailable, p, u);
}

AccountKey inPlay(OwnerId p, Unit u, const std::string& table) noexcept
{
  return playerKey(AccountType::PlayerInPlay, p, u, table);
}

AccountKey inWaitlist(OwnerId p, Unit u, const std::string& entry) noexcept
{
  return playerKey(AccountType::PlayerInWaitlist, p, u, entry);
}

TransferSpec move(const AccountKey& from, const AccountKey& to, Amount amount, std::optional<ledger_api::GroupRef> groupRef = std::nullopt) noexcept
{
  return TransferSpec{
    .from     = from,
    .to       = to,
    .amount   = amount,
    .groupRef = std::move(groupRef),
  };
}

Link session(const std::string& tableId) noexcept
{
  return Link{
    .type = LinkType::GameSession,
    .ref  = tableId,
  };
}

// `body` that moves the whole balance of `from` to `to` and closes `from`.
JournalEntrySpec drainAndClose(JournalEntrySpec body, const AccountKey& from, const AccountKey& to, const char* what) noexcept
{
  body.reads        = {from, to};
  body.closeAfter   = {from};
  body.plannerInput = from.toString() + "->" + to.toString();
  body.planner      = [from, to, what](const BalanceView& v)
  {
    return v.status(from) == AccountStatus::Open ? Plan{.transfers = {move(from, to, v.balance(from))}}
                                                 : Plan::rejected(std::string(what) + ": already closed");
  };
  return body;
}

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
                   [](const auto& a, const auto& b)
                   {
                     return a.first > b.first;
                   });
  // Largest remainder: fewer odd units than weights are left over.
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

// A hand posts its rake and rake points to one of this many shards.
constexpr std::uint32_t kHandRakeShards = 16;

// A buy-in, rebuy or auto-rebuy: available → player_in_play(table).
JournalEntrySpec buyIn(const Meta& meta, OwnerId player, const std::string& tableId, const Funds& funds, std::string idempotencyKey) noexcept
{
  return spec(JournalTemplate::PokerBoughtIn,
              meta,
              {
                .idempotencyKey = std::move(idempotencyKey),
                .links          = {session(tableId)},
                .transfers      = {move(available(player, funds.unit), inPlay(player, funds.unit, tableId), funds.amount)},
              });
}

// Seats a waitlisted player with `funds` chips (the table-rejoin rule may make it differ from what
// the entry holds): the entry pays it, what the entry holds above it goes back to available, what it
// lacks comes from available. Closes the entry.
JournalEntrySpec
seated(const Meta& meta, OwnerId player, const Funds& funds, const std::string& entryId, const std::string& tableId, std::string idempotencyKey) noexcept
{
  const AccountKey entry = inWaitlist(player, funds.unit, entryId);
  const AccountKey table = inPlay(player, funds.unit, tableId);
  const AccountKey avail = available(player, funds.unit);
  const Amount chips     = funds.amount;
  return spec(JournalTemplate::PokerBoughtIn,
              meta,
              {
                .idempotencyKey = std::move(idempotencyKey),
                .links          = {session(tableId)},
                .reads          = {entry, table, avail},
                .planner =
                  [chips, entry, table, avail](const BalanceView& v) noexcept
                {
                  if (v.status(entry) != AccountStatus::Open)
                  {
                    return Plan::rejected("waitlist entry: already closed");
                  }
                  const Amount held = v.balance(entry);
                  const Amount used = std::min(held, chips);
                  return Plan{.transfers = {move(entry, table, used), move(entry, avail, held - used), move(avail, table, chips - used)}};
                },
                .plannerInput = std::to_string(chips),
                .closeAfter   = {entry},
              });
}

// Leaves the table: all chips back to available; closes player_in_play(table).
JournalEntrySpec cashedOutAll(const Meta& meta, OwnerId player, Unit unit, const std::string& tableId, std::string idempotencyKey) noexcept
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

// Takes `funds` chips off the table to available; closes player_in_play(table) when that empties it.
JournalEntrySpec cashedOutPart(const Meta& meta, OwnerId player, const std::string& tableId, const Funds& funds, std::string idempotencyKey) noexcept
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

// The hanging account (a table or a waitlist entry) back to available, closed; once per restore run.
Result<JournalEntrySpec> restoredAccount(const Meta& meta, const AccountKey& hanging, const std::string& restoreRunId) noexcept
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

} // namespace

Result<JournalEntrySpec> waitlistReserved(const Meta& meta, const PokerWaitlistReserved& request) noexcept
{
  using R          = Result<JournalEntrySpec>;
  const auto funds = required(fundsOf(request.funds()), "funds");
  if (!funds.ok())
  {
    return R::fail(funds.error);
  }
  const OwnerId player = request.player_id().value();
  const Unit unit      = funds.value->unit;
  return R::of(spec(JournalTemplate::PokerWaitlistReserved,
                    meta,
                    {
                      .idempotencyKey = request.idempotency_key().value(),
                      .transfers      = {move(available(player, unit), inWaitlist(player, unit, request.waitlist_entry_id().value()), funds.value->amount)},
                    }));
}

Result<JournalEntrySpec> waitlistReturned(const Meta& meta, const PokerWaitlistReturned& request) noexcept
{
  using R         = Result<JournalEntrySpec>;
  const auto unit = required(unitOf(request.money_config()), "money_config");
  if (!unit.ok())
  {
    return R::fail(unit.error);
  }
  const OwnerId player = request.player_id().value();
  return R::of(spec(JournalTemplate::PokerWaitlistReturned,
                    meta,
                    drainAndClose({.idempotencyKey = request.idempotency_key().value()},
                                  inWaitlist(player, *unit.value, request.waitlist_entry_id().value()),
                                  available(player, *unit.value),
                                  "waitlist entry")));
}

Result<JournalEntrySpec> boughtIn(const Meta& meta, const PokerBoughtIn& request) noexcept
{
  using R          = Result<JournalEntrySpec>;
  const auto funds = required(fundsOf(request.funds()), "funds");
  if (!funds.ok())
  {
    return R::fail(funds.error);
  }
  const OwnerId player = request.player_id().value();
  if (const auto& entry = request.waitlist_entry_id())
  {
    return R::of(seated(meta, player, *funds.value, entry->value(), request.table_id().value(), request.idempotency_key().value()));
  }
  return R::of(buyIn(meta, player, request.table_id().value(), *funds.value, request.idempotency_key().value()));
}

JournalEntrySpec
boughtIn(const Meta& meta, OwnerId player, Unit unit, const std::string& entryId, const std::string& tableId, std::string idempotencyKey) noexcept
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

Result<JournalEntrySpec> cashedOut(const Meta& meta, const PokerCashedOut& request) noexcept
{
  using R         = Result<JournalEntrySpec>;
  const auto unit = required(unitOf(request.money_config()), "money_config");
  if (!unit.ok())
  {
    return R::fail(unit.error);
  }
  const OwnerId player = request.player_id().value();
  if (const auto funds = fundsOf(request.funds()))
  {
    if (funds->unit != *unit.value)
    {
      return R::fail("every amount of the request must be in the same money type and currency (" + unit.value->toString() + ")");
    }
    return R::of(cashedOutPart(meta, player, request.table_id().value(), *funds, request.idempotency_key().value()));
  }
  return R::of(cashedOutAll(meta, player, *unit.value, request.table_id().value(), request.idempotency_key().value()));
}

Result<JournalEntrySpec> restored(const Meta& meta, const PokerRestored& request) noexcept
{
  const auto unit = required(unitOf(request.money_config()), "money_config");
  if (!unit.ok())
  {
    return Result<JournalEntrySpec>::fail(unit.error);
  }
  const AccountType type = request.kind() == ledger_api::HangingMoney::Table ? AccountType::PlayerInPlay : AccountType::PlayerInWaitlist;
  return restoredAccount(meta, playerKey(type, request.player_id().value(), *unit.value, request.ref().value()), request.restore_run_id().value());
}

Result<JournalEntrySpec> rakebackPaid(const Meta& meta, const PokerRakebackPaid& request) noexcept
{
  using R          = Result<JournalEntrySpec>;
  const auto funds = required(fundsOf(request.funds()), "funds");
  if (!funds.ok())
  {
    return R::fail(funds.error);
  }
  const OwnerId player                     = request.player_id().value();
  const Unit unit                          = funds.value->unit;
  const std::optional<std::string> tableId = textOf(request.table_id());
  return R::of(
    spec(JournalTemplate::PokerRakebackPaid,
         meta,
         {
           .idempotencyKey = request.idempotency_key().value(),
           .links          = tableId ? std::vector<Link>{session(*tableId)} : std::vector<Link>{},
           .transfers      = {move(
             houseKey(AccountType::HouseRakebackExpense, unit), tableId ? inPlay(player, unit, *tableId) : available(player, unit), funds.value->amount)},
         }));
}

Result<HandAllocation> allocateHand(const HandSettlementArgs& args) noexcept
{
  using R = Result<HandAllocation>;
  if (args.pots.empty())
  {
    return R::fail("hand has no pots");
  }
  HandAllocation out;
  std::uint64_t potIndex = 0;
  for (const Pot& pot : args.pots)
  {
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
    std::uint64_t i                      = 0;
    for (const auto& c : pot.contributions)
    {
      const auto* const rakeShare = boxpp::elementAt(rakeShares, i++);
      if (!rakeShare)
      {
        return R::fail(where + "the rake split lost a contribution");
      }
      if (*rakeShare > 0)
      {
        out.edges.push_back({c.player, std::nullopt, *rakeShare, potIndex});
      }
      const std::vector<Amount> prizes = split(c.amount - *rakeShare, shares);
      std::uint64_t j                  = 0;
      for (const auto& winner : pot.winners)
      {
        const auto* const prize = boxpp::elementAt(prizes, j++);
        if (!prize || *prize == 0 || winner.player == c.player)
        {
          continue;
        }
        out.edges.push_back({c.player, winner.player, *prize, potIndex});
      }
    }
    const auto rake = checked::add(out.rake, pot.rake);
    if (!rake)
    {
      return R::fail("the hand's rake overflows");
    }
    out.rake = *rake;
    ++potIndex;
  }
  for (const auto& e : out.edges)
  {
    Amount& from    = out.net.try_emplace(e.fromPlayer, 0).first->second;
    const auto lost = checked::sub(from, e.amount);
    if (!lost)
    {
      return R::fail("a player's net overflows");
    }
    from = *lost;
    if (e.toPlayer)
    {
      Amount& to     = out.net.try_emplace(*e.toPlayer, 0).first->second;
      const auto won = checked::add(to, e.amount);
      if (!won)
      {
        return R::fail("a player's net overflows");
      }
      to = *won;
    }
  }
  return R::of(std::move(out));
}

Result<JournalEntrySpec> handSettled(const Meta& meta, const HandSettlementArgs& args) noexcept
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
    const auto allocated  = a.net.find(p);
    const auto sent       = args.reportedNet.find(p);
    const Amount mine     = allocated != a.net.end() ? allocated->second : 0;
    const Amount reported = sent != args.reportedNet.end() ? sent->second : 0;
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
    // The pot's index is the transfer's group: a text its type refuses is a refused hand.
    const auto pot = ledger_api::GroupRef::create(std::to_string(e.pot));
    if (!pot.value)
    {
      return R::fail("pot " + std::to_string(e.pot) + ": " + pot.error.value_or("invalid group ref"));
    }
    transfers.push_back(
      move(inPlay(e.fromPlayer, args.unit, args.tableId), e.toPlayer ? inPlay(*e.toPlayer, args.unit, args.tableId) : rake, e.amount, *pot.value));
    if (!e.toPlayer)
    {
      Amount& sum     = raked.try_emplace(e.fromPlayer, 0).first->second;
      const auto paid = checked::add(sum, e.amount);
      if (!paid)
      {
        return R::fail("a player's rake overflows");
      }
      sum = *paid;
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

std::vector<Amount> rakePoints(Amount rake, const std::vector<NetResult>& players) noexcept
{
  std::vector<Amount> points;
  points.reserve(players.size());
  __int128 weights = 0;
  bool negative    = false;
  for (const auto& p : players)
  {
    weights += p.participation;
    negative = negative || p.participation < 0;
  }
  // Points that fit an Amount: rake x 10^6 does, and so does every share of it.
  if (rake <= 0 || weights <= 0 || negative || rake > std::numeric_limits<Amount>::max() / chart::kRakePointsPerMinor)
  {
    return std::vector<Amount>(players.size(), 0);
  }
  const __int128 total = static_cast<__int128>(rake) * chart::kRakePointsPerMinor;
  __int128 given       = 0;
  std::vector<std::pair<__int128, std::uint64_t>> remainders; // (remainder, index)
  for (const auto& p : players)
  {
    const __int128 share = total * p.participation;              // < 2^63 x 2^63: fits
    const Amount mine    = static_cast<Amount>(share / weights); // at most total
    remainders.emplace_back(share % weights, points.size());
    points.push_back(mine);
    given += mine;
  }
  std::stable_sort(remainders.begin(),
                   remainders.end(),
                   [](const auto& l, const auto& r)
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

Result<JournalEntrySpec> handNetsSettled(const Meta& meta, const PokerHandNetsSettled& request) noexcept
{
  using R              = Result<JournalEntrySpec>;
  const auto rakeFunds = required(fundsOf(request.rake()), "rake");
  if (!rakeFunds.ok())
  {
    return R::fail(rakeFunds.error);
  }
  std::vector<NetResult> players;
  players.reserve(request.players().size());
  for (const auto& p : request.players())
  {
    const auto net = required(fundsOf(p.net()), "net");
    if (!net.ok())
    {
      return R::fail(net.error);
    }
    players.push_back({
      .player        = p.player_id().value(),
      .net           = *net.value,
      .participation = p.participation().value(),
      .leftTable     = p.left_table(),
    });
  }
  const std::string tableId = request.table_id().value();
  const std::string handId  = request.hand_id().value();
  if (players.empty())
  {
    return R::fail("hand has no players");
  }
  const Unit unit         = rakeFunds.value->unit;
  const Amount rakeAmount = rakeFunds.value->amount;
  if (rakeAmount < 0)
  {
    return R::fail("rake is negative");
  }
  std::set<OwnerId> seen;
  Amount sum     = 0;
  Amount weights = 0;
  for (const auto& p : players)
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

  const auto shard      = shardOf(handId, kHandRakeShards);
  const AccountKey rake = houseKey(AccountType::HouseRake, unit, shard);

  // Losers pay the winners, then the rake: the rake is the last "winner", so no table account
  // dips below zero inside the entry and the house takes exactly what the pots were raked.
  std::vector<std::pair<OwnerId, Amount>> losers;
  std::vector<std::pair<std::optional<OwnerId>, Amount>> winners;
  for (const auto& p : players)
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
      auto* const next = boxpp::elementAt(winners, w);
      if (!next)
      {
        return R::fail("the losers owe more than the winners and the rake take");
      }
      auto& [winner, due] = *next;
      const Amount moved  = std::min(owes, due);
      transfers.push_back(move(inPlay(loser, unit, tableId), winner ? inPlay(*winner, unit, tableId) : rake, moved));
      owes -= moved;
      due -= moved;
      if (due == 0)
      {
        ++w;
      }
    }
  }

  // Participation rake, exact, in points.
  if (pointsUnit)
  {
    const auto points = rakePoints(rakeAmount, players);
    std::uint64_t i   = 0;
    for (const auto& p : players)
    {
      const auto* const mine = boxpp::elementAt(points, i++);
      if (mine && *mine > 0)
      {
        transfers.push_back(
          move(houseKey(AccountType::HouseRakePointsIssuer, *pointsUnit, shard), playerKey(AccountType::PlayerRakePoints, p.player, *pointsUnit), *mine));
      }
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
  for (const auto& p : players)
  {
    if (!p.leftTable)
    {
      continue;
    }
    const AccountKey key = inPlay(p.player, unit, tableId);
    leaving.emplace_back(key, p.net.amount);
    reads.push_back(key);
    plannerInput += std::to_string(p.player) + ";";
  }
  const auto closeLeavers = [leaving](const BalanceView& v)
  {
    std::vector<AccountKey> close;
    for (const auto& [key, net] : leaving)
    {
      if (v.status(key) == AccountStatus::Open && checked::add(v.balance(key), net) == std::optional<Amount>(0))
      {
        close.push_back(key);
      }
    }
    return Plan{.closeAfter = std::move(close)};
  };
  return R::of(spec(JournalTemplate::PokerHandNetsSettled,
                    meta,
                    {
                      .idempotencyKey = "hand:" + tableId + ":" + handId,
                      .links          = {session(tableId),
                                         Link{
                                           .type = LinkType::GameRound,
                                           .ref  = handId,
                                }},
                      .transfers      = std::move(transfers),
                      .reads          = std::move(reads),
                      .planner        = leaving.empty() ? Planner{} : Planner{closeLeavers},
                      .plannerInput   = std::move(plannerInput),
                    }));
}

} // namespace ledger::templates::poker
