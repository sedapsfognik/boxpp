#include "ledger/templates/poker.h"

#include "HandAllocationValidator.hpp"
#include "HandEdgeValidator.hpp"
#include "PlayerNetValidator.hpp"
#include "generated/cpp/types/CentsOrZero.hpp"
#include "ledger/core/checked.h"
#include "ledger/templates/chart.h"

#include <algorithm>
#include <limits>
#include <map>
#include <set>

#include <boxpp/safe.hpp>

namespace ledger::templates::poker
{

namespace
{

using R = Result<JournalEntrySpec>;

Result<Account> available(const PlayerId& player, const MoneyConfig& money) noexcept
{
  return playerAccount(AccountType::PlayerAvailable, player, money);
}

Result<Account> inPlay(const PlayerId& player, const MoneyConfig& money, const RefId& table) noexcept
{
  return playerAccount(AccountType::PlayerInPlay, player, money, table.value());
}

Result<Account> inWaitlist(const PlayerId& player, const MoneyConfig& money, const RefId& entry) noexcept
{
  return playerAccount(AccountType::PlayerInWaitlist, player, money, entry.value());
}

Result<JournalEntryLink> session(const RefId& table) noexcept
{
  return link(LinkType::GameSession, table.value());
}

// The error of the first of `results` that has no value (call it when one hasn't).
template<class T, class... Rest>
std::string firstError(const Result<T>& first, const Result<Rest>&... rest) noexcept
{
  if constexpr (sizeof...(Rest) == 0)
  {
    return first.error;
  }
  else
  {
    return first.value ? firstError(rest...) : first.error;
  }
}

// A journal entry that moves the whole balance of `from` to `to` and closes `from`; refused when
// `from` is already closed.
R drainAndClose(const JournalTemplate templ,
                const UpdateBalanceReason reason,
                const IdempotencyKey& key,
                const std::vector<JournalEntryLink>& links,
                const Account& from,
                const Account& to,
                const std::string& what) noexcept
{
  return spec(
    {
      .template_id      = templ,
      .template_version = chart::version1(),
      .reason_id        = reason,
      .idempotency_key  = key,
      .links            = links,
      .reads            = {from, to},
      .planner_input    = toText(from) + "->" + toText(to),
      .close_after      = {from},
    },
    [from, to, what](const BalanceView& v) noexcept
    {
      return v.status(from) == AccountStatus::Open ? moves({transferIfAny(from, to, v.balance(from))}) : rejected(what + ": already closed");
    });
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
                   [](const auto& a, const auto& b) noexcept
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

// A buy-in, rebuy or auto-rebuy: available → player_in_play(table).
R buyIn(const PokerBoughtIn& request) noexcept
{
  const MoneyConfig money = moneyOf(request.funds());
  const auto chips = transfer(available(request.player_id(), money), inPlay(request.player_id(), money, request.table_id()), request.funds().amount().value());
  const auto onTable = session(request.table_id());
  if (!chips.value || !onTable.value)
  {
    return R::fail(firstError(chips, onTable));
  }
  return spec({
    .template_id      = JournalTemplate::PokerBoughtIn,
    .template_version = chart::version1(),
    .reason_id        = request.reason_id(),
    .idempotency_key  = request.idempotency_key(),
    .links            = {*onTable.value},
    .transfers        = {*chips.value},
  });
}

// Seats a waitlisted player with `funds` chips (the table-rejoin rule may make it differ from what
// the entry holds): the entry pays it, what the entry holds above it goes back to available, what it
// lacks comes from available. Closes the entry.
R seated(const PokerBoughtIn& request, const RefId& entryId) noexcept
{
  const MoneyConfig money = moneyOf(request.funds());
  const auto entry        = inWaitlist(request.player_id(), money, entryId);
  const auto table        = inPlay(request.player_id(), money, request.table_id());
  const auto avail        = available(request.player_id(), money);
  const auto onTable      = session(request.table_id());
  if (!entry.value || !table.value || !avail.value || !onTable.value)
  {
    return R::fail(firstError(entry, table, avail, onTable));
  }
  const Amount chips = request.funds().amount().value();
  return spec(
    {
      .template_id      = JournalTemplate::PokerBoughtIn,
      .template_version = chart::version1(),
      .reason_id        = request.reason_id(),
      .idempotency_key  = request.idempotency_key(),
      .links            = {*onTable.value},
      .reads            = {*entry.value, *table.value, *avail.value},
      .planner_input    = std::to_string(chips),
      .close_after      = {*entry.value},
    },
    [chips, entry = *entry.value, table = *table.value, avail = *avail.value](const BalanceView& v) noexcept
    {
      if (v.status(entry) != AccountStatus::Open)
      {
        return rejected("waitlist entry: already closed");
      }
      const Amount held = v.balance(entry);
      const Amount used = std::min(held, chips);
      return moves({transferIfAny(entry, table, used), transferIfAny(entry, avail, held - used), transferIfAny(avail, table, chips - used)});
    });
}

// Leaves the table: all chips back to available; closes player_in_play(table).
R cashedOutAll(const PokerCashedOut& request) noexcept
{
  const auto table   = inPlay(request.player_id(), request.money_config(), request.table_id());
  const auto avail   = available(request.player_id(), request.money_config());
  const auto onTable = session(request.table_id());
  if (!table.value || !avail.value || !onTable.value)
  {
    return R::fail(firstError(table, avail, onTable));
  }
  return drainAndClose(JournalTemplate::PokerCashedOut, request.reason_id(), request.idempotency_key(), {*onTable.value}, *table.value, *avail.value, "table");
}

// Takes `funds` chips off the table to available; closes player_in_play(table) when that empties it.
R cashedOutPart(const PokerCashedOut& request, const Funds& funds) noexcept
{
  const MoneyConfig money = moneyOf(funds);
  const Amount amount     = funds.amount().value();
  const auto table        = inPlay(request.player_id(), money, request.table_id());
  const auto chips        = transfer(table, available(request.player_id(), money), amount);
  const auto onTable      = session(request.table_id());
  if (!table.value || !chips.value || !onTable.value)
  {
    return R::fail(firstError(table, chips, onTable));
  }
  return spec(
    {
      .template_id      = JournalTemplate::PokerCashedOut,
      .template_version = chart::version1(),
      .reason_id        = request.reason_id(),
      .idempotency_key  = request.idempotency_key(),
      .links            = {*onTable.value},
      .transfers        = {*chips.value},
      .reads            = {*table.value},
      .planner_input    = "close-if-empty",
    },
    // The planner sees the balance before this journal entry: taking all of it closes the table.
    [table = *table.value, amount](const BalanceView& v) noexcept
    {
      return v.balance(table) == amount ? planned({}, {table}) : planned({});
    });
}

} // namespace

Result<JournalEntrySpec> waitlistReserved(const PokerWaitlistReserved& request) noexcept
{
  const MoneyConfig money = moneyOf(request.funds());
  const auto reserve =
    transfer(available(request.player_id(), money), inWaitlist(request.player_id(), money, request.waitlist_entry_id()), request.funds().amount().value());
  if (!reserve.value)
  {
    return R::fail(reserve.error);
  }
  return spec({
    .template_id      = JournalTemplate::PokerWaitlistReserved,
    .template_version = chart::version1(),
    .reason_id        = UpdateBalanceReason::WaitlistReserve,
    .idempotency_key  = request.idempotency_key(),
    .transfers        = {*reserve.value},
  });
}

Result<JournalEntrySpec> waitlistReturned(const PokerWaitlistReturned& request) noexcept
{
  const auto entry = inWaitlist(request.player_id(), request.money_config(), request.waitlist_entry_id());
  const auto avail = available(request.player_id(), request.money_config());
  if (!entry.value || !avail.value)
  {
    return R::fail(firstError(entry, avail));
  }
  return drainAndClose(
    JournalTemplate::PokerWaitlistReturned, UpdateBalanceReason::WaitlistReturn, request.idempotency_key(), {}, *entry.value, *avail.value, "waitlist entry");
}

Result<JournalEntrySpec> boughtIn(const PokerBoughtIn& request) noexcept
{
  const auto& entry = request.waitlist_entry_id();
  return entry ? seated(request, *entry) : buyIn(request);
}

Result<JournalEntrySpec>
boughtIn(const PlayerId& player, const MoneyConfig& money, const RefId& waitlistEntryId, const RefId& tableId, const IdempotencyKey& key) noexcept
{
  const auto entry   = inWaitlist(player, money, waitlistEntryId);
  const auto table   = inPlay(player, money, tableId);
  const auto onTable = session(tableId);
  if (!entry.value || !table.value || !onTable.value)
  {
    return R::fail(firstError(entry, table, onTable));
  }
  return drainAndClose(JournalTemplate::PokerBoughtIn, UpdateBalanceReason::BuyIn, key, {*onTable.value}, *entry.value, *table.value, "waitlist entry");
}

Result<JournalEntrySpec> cashedOut(const PokerCashedOut& request) noexcept
{
  const auto& funds = request.funds();
  if (!funds)
  {
    return cashedOutAll(request);
  }
  if (moneyOf(*funds) != request.money_config())
  {
    return R::fail("every amount of the request must be in the same money type and currency (" + toText(request.money_config()) + ")");
  }
  return cashedOutPart(request, *funds);
}

Result<JournalEntrySpec> restored(const PokerRestored& request) noexcept
{
  const AccountType type = request.kind() == ledger_api::HangingMoney::Table ? AccountType::PlayerInPlay : AccountType::PlayerInWaitlist;
  const auto hanging     = playerAccount(type, request.player_id(), request.money_config(), request.ref().value());
  const auto avail       = available(request.player_id(), request.money_config());
  const auto run         = link(LinkType::RestoreRun, request.restore_run_id().value());
  if (!hanging.value || !avail.value || !run.value)
  {
    return R::fail(firstError(hanging, avail, run));
  }
  // Once per restore run and account.
  const auto key = made(IdempotencyKey::create("restore:" + request.restore_run_id().value() + ":" + toText(*hanging.value)));
  if (!key.value)
  {
    return R::fail(key.error);
  }
  return drainAndClose(
    JournalTemplate::PokerRestored, UpdateBalanceReason::MaintenanceRestore, *key.value, {*run.value}, *hanging.value, *avail.value, "hanging money");
}

Result<JournalEntrySpec> rakebackPaid(const PokerRakebackPaid& request) noexcept
{
  const MoneyConfig money = moneyOf(request.funds());
  const auto& table       = request.table_id();
  const auto paid         = transfer(houseAccount(AccountType::HouseRakebackExpense, money),
                             table ? inPlay(request.player_id(), money, *table) : available(request.player_id(), money),
                             request.funds().amount().value());
  const auto links        = table ? all({session(*table)}) : all<JournalEntryLink>({});
  if (!paid.value || !links.value)
  {
    return R::fail(firstError(paid, links));
  }
  return spec({
    .template_id      = JournalTemplate::PokerRakebackPaid,
    .template_version = chart::version1(),
    .reason_id        = UpdateBalanceReason::Rakeback,
    .idempotency_key  = request.idempotency_key(),
    .links            = *links.value,
    .transfers        = {*paid.value},
  });
}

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
  const auto alloc = allocateHand(hand);
  if (!alloc.value)
  {
    return R::fail(alloc.error);
  }
  const HandAllocation& a = *alloc.value;

  if (a.rake().value() != hand.reported_rake().value())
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
  const MoneyConfig& money     = hand.money_config();
  const auto pointsMoneyConfig = chart::rakePointsMoneyConfig(money);
  if (!pointsMoneyConfig)
  {
    return R::fail("money type " + ledger_api::toStringStd(money.money_type_id()) + " is never raked");
  }

  const std::string shard = shardOf(hand.hand_id().value(), hand.rake_shards());
  const auto rake         = houseAccount(AccountType::HouseRake, money, shard);
  const auto issuer       = houseAccount(AccountType::HouseRakePointsIssuer, *pointsMoneyConfig, shard);
  std::vector<TransferLine> transfers;
  std::map<PlayerId, Amount> raked; // who paid how much rake: exact here, so points = rake x 10^6
  for (const auto& e : a.edges())
  {
    // The pot's index is the transfer's group: a text its type refuses is a refused hand.
    const auto pot = made(GroupRef::create(std::to_string(e.pot())));
    if (!pot.value)
    {
      return R::fail("pot " + std::to_string(e.pot()) + ": " + pot.error);
    }
    const auto& winner = e.to_player_id();
    const auto line =
      transfer(inPlay(e.from_player_id(), money, hand.table_id()), winner ? inPlay(*winner, money, hand.table_id()) : rake, e.amount().value(), *pot.value);
    if (!line.value)
    {
      return R::fail(line.error);
    }
    transfers.push_back(*line.value);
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
    const auto line = transfer(issuer, playerAccount(AccountType::PlayerRakePoints, player, *pointsMoneyConfig), *points);
    if (!line.value)
    {
      return R::fail(line.error);
    }
    transfers.push_back(*line.value);
  }
  const auto key   = made(IdempotencyKey::create("hand:" + hand.table_id().value() + ":" + hand.hand_id().value()));
  const auto links = all({session(hand.table_id()), link(LinkType::GameRound, hand.hand_id().value())});
  if (!key.value || !links.value)
  {
    return R::fail(firstError(key, links));
  }
  return spec({
    .template_id      = JournalTemplate::PokerHandSettled,
    .template_version = chart::version1(),
    .reason_id        = hand.reason_id(),
    .idempotency_key  = *key.value,
    .links            = *links.value,
    .transfers        = std::move(transfers),
  });
}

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
  const RefId& tableId = request.table_id();
  if (request.players().empty())
  {
    return R::fail("hand has no players");
  }
  const MoneyConfig money = moneyOf(request.rake());
  const Amount rakeAmount = request.rake().amount().value();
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
    if (moneyOf(p.net()) != money)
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
  const auto pointsMoneyConfig = chart::rakePointsMoneyConfig(money);
  if (rakeAmount > 0 && !pointsMoneyConfig)
  {
    return R::fail("money type " + ledger_api::toStringStd(money.money_type_id()) + " is never raked");
  }

  const std::string shard = shardOf(request.hand_id().value(), kHandRakeShards);
  const auto rake         = houseAccount(AccountType::HouseRake, money, shard);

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
      auto& [winner, due] = *next;
      const Amount moved  = std::min(owes, due);
      const auto line     = transfer(inPlay(loser, money, tableId), winner ? inPlay(*winner, money, tableId) : rake, moved);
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
  if (pointsMoneyConfig)
  {
    const auto points = rakePoints(rakeAmount, request.players());
    const auto issuer = houseAccount(AccountType::HouseRakePointsIssuer, *pointsMoneyConfig, shard);
    std::uint64_t i   = 0;
    for (const auto& p : request.players())
    {
      const auto* const mine = boxpp::elementAt(points, i++);
      if (!mine || *mine <= 0)
      {
        continue;
      }
      const auto line = transfer(issuer, playerAccount(AccountType::PlayerRakePoints, p.player_id(), *pointsMoneyConfig), *mine);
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
    const auto table = inPlay(p.player_id(), money, tableId);
    if (!table.value)
    {
      return R::fail(table.error);
    }
    leaving.emplace_back(*table.value, p.net().amount().value());
    reads.push_back(*table.value);
    plannerInput += std::to_string(p.player_id().value()) + ";";
  }
  const auto closeLeavers = [leaving](const BalanceView& v) noexcept
  {
    std::vector<Account> close;
    for (const auto& [table, net] : leaving)
    {
      if (v.status(table) == AccountStatus::Open && checked::add(v.balance(table), net) == std::optional<Amount>(0))
      {
        close.push_back(table);
      }
    }
    return planned({}, std::move(close));
  };
  const auto key   = made(IdempotencyKey::create("hand:" + tableId.value() + ":" + request.hand_id().value()));
  const auto links = all({session(tableId), link(LinkType::GameRound, request.hand_id().value())});
  if (!key.value || !links.value)
  {
    return R::fail(firstError(key, links));
  }
  return spec(
    {
      .template_id      = JournalTemplate::PokerHandNetsSettled,
      .template_version = chart::version1(),
      .reason_id        = request.reason_id(),
      .idempotency_key  = *key.value,
      .links            = *links.value,
      .transfers        = std::move(transfers),
      .reads            = std::move(reads),
      .planner_input    = std::move(plannerInput),
    },
    leaving.empty() ? Planner{} : Planner{closeLeavers});
}

} // namespace ledger::templates::poker
