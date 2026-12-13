#include "ledger/templates/poker.h"

#include "PokerBoughtInValidator.hpp"
#include "PokerCashedOutValidator.hpp"
#include "PokerRestoredValidator.hpp"
#include "PokerWaitlistReservedValidator.hpp"
#include "PokerWaitlistReturnedValidator.hpp"
#include "test_support.h"

#include <random>

#include <gtest/gtest.h>

using namespace ledger;
using namespace ledger::chart;
using namespace ledger::templates::poker;
using ledger::test::kEur;
using ledger::test::MemoryLedger;

namespace
{

const OwnerId alice = 1, bob = 2, carol = 3;

AccountKey inPlay(OwnerId p, const std::string& table = "t1")
{
  return playerKey(AccountType::PlayerInPlay, p, kEur, table);
}

void seat(MemoryLedger& m, OwnerId p, Amount chips, const std::string& table = "t1")
{
  m.fund(p, chips);
  const std::string player = std::to_string(p);
  const std::string json   = R"({"player_id":)" + player + R"(,"idempotency_key":"buyin:)" + table + ":" + player + R"(","reason_id":12,"table_id":")" + table +
                           R"(","funds":{"money_type_id":1,"currency_id":978,"amount":)" + std::to_string(chips) + "}}";
  auto out = m.ledger.post(boughtIn(test::meta(), test::request<PokerBoughtInValidator>(json)));
  ASSERT_EQ(out.result, PostingResult::Posted) << out.message;
}

// The restore of `p`'s chips at table `table` (EUR) in restore run `run`.
PokerRestored restoreOf(OwnerId p, const std::string& table, const std::string& run)
{
  return test::request<PokerRestoredValidator>(R"({"player_id":)" + std::to_string(p) +
                                               R"(,"money_config":{"money_type_id":1,"currency_id":978},"kind":1,"ref":")" + table + R"(","restore_run_id":")" +
                                               run + R"("})");
}

HandSettlementArgs docExample()
{
  // Appendix F §F.2: pot 80, A put in 50, B put in 30, C wins, rake 3.
  HandSettlementArgs h;
  h.tableId      = "t1";
  h.handId       = "h1";
  h.unit         = kEur;
  h.pots         = {Pot{3, {{alice, 50}, {bob, 30}}, {{carol, 1}}}};
  h.reportedNet  = {{alice, -50}, {bob, -30}, {carol, 77}};
  h.reportedRake = 3;
  return h;
}

} // namespace

TEST(HandAllocation, DocExampleIsPairwiseAndExact)
{
  auto r = allocateHand(docExample());
  ASSERT_TRUE(r.ok()) << r.error;
  const auto& a = *r.value;
  // Rake 3 split 1.875 / 1.125 → largest remainder gives the odd chip to A.
  using Edge = std::pair<OwnerId, std::optional<OwnerId>>;
  std::map<Edge, Amount> edges;
  for (const auto& e : a.edges)
  {
    edges.try_emplace(Edge{e.fromPlayer, e.toPlayer}, 0).first->second += e.amount;
  }
  EXPECT_EQ(test::countOf(edges, Edge{alice, std::nullopt}), 2);
  EXPECT_EQ(test::countOf(edges, Edge{bob, std::nullopt}), 1);
  EXPECT_EQ(test::countOf(edges, Edge{alice, carol}), 48);
  EXPECT_EQ(test::countOf(edges, Edge{bob, carol}), 29);
  EXPECT_EQ(test::valueOf(a.net, alice), -50);
  EXPECT_EQ(test::valueOf(a.net, bob), -30);
  EXPECT_EQ(test::valueOf(a.net, carol), 77);
  EXPECT_EQ(a.rake, 3);
}

TEST(HandAllocation, SidePotsAreAllocatedSeparately)
{
  // A all-in 20; B and C 50 each. A wins the main pot (rake 3), B wins the side pot.
  HandSettlementArgs h;
  h.tableId = "t1";
  h.handId  = "h2";
  h.unit    = kEur;
  h.pots    = {Pot{3, {{alice, 20}, {bob, 20}, {carol, 20}}, {{alice, 1}}}, Pot{0, {{bob, 30}, {carol, 30}}, {{bob, 1}}}};
  auto r    = allocateHand(h);
  ASSERT_TRUE(r.ok()) << r.error;
  EXPECT_EQ(test::valueOf(r.value->net, alice), 37);
  EXPECT_EQ(test::valueOf(r.value->net, bob), 10);
  EXPECT_EQ(test::valueOf(r.value->net, carol), -50);
  for (const auto& e : r.value->edges)
  {
    if (e.toPlayer == bob)
    {
      EXPECT_EQ(e.pot, 1u) << "bob only wins from the side pot";
    }
    EXPECT_NE(e.toPlayer, std::optional<OwnerId>(e.fromPlayer)) << "no self transfers";
  }
}

TEST(HandAllocation, SplitPotIsDeterministic)
{
  HandSettlementArgs h;
  h.handId  = "h3";
  h.tableId = "t1";
  h.unit    = kEur;
  h.pots    = {Pot{1, {{alice, 50}, {bob, 50}}, {{alice, 1}, {bob, 1}}}};
  auto r1 = allocateHand(h), r2 = allocateHand(h);
  ASSERT_TRUE(r1.ok());
  ASSERT_TRUE(r2.ok());
  ASSERT_EQ(r1.value->edges.size(), r2.value->edges.size());
  for (std::uint64_t i = 0; i < r1.value->edges.size(); ++i)
  {
    EXPECT_EQ(test::itemAt(r1.value->edges, i).amount, test::itemAt(r2.value->edges, i).amount);
  }
  EXPECT_EQ(test::valueOf(r1.value->net, alice) + test::valueOf(r1.value->net, bob), -1);
}

TEST(HandAllocation, RejectsInconsistentInput)
{
  // docExample() with its main pot changed by `change`.
  const auto withMainPot = [](const auto& change)
  {
    auto h = docExample();
    if (auto* const pot = boxpp::firstOf(h.pots))
    {
      change(*pot);
    }
    return h;
  };
  EXPECT_FALSE(allocateHand(withMainPot(
                              [](Pot& pot)
                              {
                                pot.rake = 81;
                              }))
                 .ok());
  EXPECT_FALSE(allocateHand(withMainPot(
                              [](Pot& pot)
                              {
                                pot.winners.clear();
                              }))
                 .ok());
  EXPECT_FALSE(allocateHand(withMainPot(
                              [](Pot& pot)
                              {
                                pot.contributions.push_back({alice, 1});
                              }))
                 .ok())
    << "player contributes twice";
  EXPECT_FALSE(allocateHand(withMainPot(
                              [](Pot& pot)
                              {
                                if (auto* const first = boxpp::firstOf(pot.contributions))
                                {
                                  first->amount = 0;
                                }
                              }))
                 .ok());
  auto h = docExample();
  h.pots.clear();
  EXPECT_FALSE(allocateHand(h).ok());
}

TEST(HandAllocation, RandomHandsConserveChips)
{
  std::mt19937 rng(7);
  for (int iter = 0; iter < 2000; ++iter)
  {
    HandSettlementArgs h;
    h.unit      = kEur;
    int pots    = rng() % 3 + 1;
    Amount rake = 0;
    for (int p = 0; p < pots; ++p)
    {
      Pot pot;
      int n        = rng() % 6 + 2;
      Amount total = 0;
      for (int i = 0; i < n; ++i)
      {
        Amount c = rng() % 1000 + 1;
        pot.contributions.push_back({static_cast<OwnerId>(i + 1), c});
        total += c;
      }
      int w = rng() % 3 + 1;
      for (int i = 0; i < w; ++i)
      {
        pot.winners.push_back({static_cast<OwnerId>(rng() % 9 + 1), static_cast<uint32_t>(rng() % 3 + 1)});
      }
      std::sort(pot.winners.begin(),
                pot.winners.end(),
                [](auto& x, auto& y)
                {
                  return x.player < y.player;
                });
      pot.winners.erase(std::unique(pot.winners.begin(),
                                    pot.winners.end(),
                                    [](auto& x, auto& y)
                                    {
                                      return x.player == y.player;
                                    }),
                        pot.winners.end());
      pot.rake = rng() % (total / 10 + 1);
      rake += pot.rake;
      h.pots.push_back(pot);
    }
    auto r = allocateHand(h);
    ASSERT_TRUE(r.ok()) << r.error;
    Amount netSum = 0;
    for (const auto& [p, n] : r.value->net)
    {
      netSum += n;
    }
    EXPECT_EQ(netSum, -rake);
    Amount rakeEdges = 0;
    for (const auto& e : r.value->edges)
    {
      EXPECT_GT(e.amount, 0);
      if (!e.toPlayer)
      {
        rakeEdges += e.amount;
      }
    }
    EXPECT_EQ(rakeEdges, rake);
  }
}

TEST(Poker, CashGameRoundTrip)
{
  MemoryLedger m;
  seat(m, alice, 100);
  seat(m, bob, 100);
  seat(m, carol, 100);
  EXPECT_EQ(m.available(alice), 0);

  auto spec = handSettled(test::meta(UpdateBalanceReason::WinLoss), docExample());
  ASSERT_TRUE(spec.ok()) << spec.error;
  auto out = m.ledger.post(*spec.value);
  ASSERT_EQ(out.result, PostingResult::Posted) << out.message;
  EXPECT_EQ(m.balance(inPlay(alice)), 50);
  EXPECT_EQ(m.balance(inPlay(bob)), 70);
  EXPECT_EQ(m.balance(inPlay(carol)), 177);
  EXPECT_EQ(m.balance(houseKey(AccountType::HouseRake, kEur, templates::shardOf("h1", 16))), 3);

  // The entry records who paid whom, per pot, and links table and hand; then each raked
  // player's rake points (exact here: rake x 10^6), which carry no pot.
  const auto e = m.entry(out.entryId);
  ASSERT_TRUE(e);
  ASSERT_EQ(e->transfers().size(), 6u);
  for (std::uint64_t i = 0; i < 4; ++i)
  {
    const auto* const t = test::modelAt(e->transfers(), i);
    ASSERT_TRUE(t);
    EXPECT_EQ(test::plain(t->group_ref()), "0");
  }
  for (std::uint64_t i = 4; i < 6; ++i)
  {
    const auto* const t = test::modelAt(e->transfers(), i);
    ASSERT_TRUE(t);
    EXPECT_EQ(test::plain(t->group_ref()), std::nullopt);
  }
  const Unit points = *rakePointsUnit(kEur);
  Amount issued     = 0;
  for (OwnerId p : {alice, bob, carol})
  {
    issued += m.balance(playerKey(AccountType::PlayerRakePoints, p, points));
  }
  EXPECT_EQ(issued, 3 * kRakePointsPerMinor);
  EXPECT_EQ(m.entriesByLink(Link{LinkType::GameRound, "h1"}).size(), 1u);
  EXPECT_EQ(m.ledger.post(*spec.value).result, PostingResult::AlreadyPosted) << "a resent hand result posts nothing";

  ASSERT_EQ(
    m.ledger
      .post(cashedOut(test::meta(),
                      test::request<PokerCashedOutValidator>(
                        R"({"player_id":3,"idempotency_key":"co:C","reason_id":15,"table_id":"t1","money_config":{"money_type_id":1,"currency_id":978}})")))
      .result,
    PostingResult::Posted);
  EXPECT_EQ(m.available(carol), 177);
  EXPECT_EQ(test::statusOf(m.account(inPlay(carol))), AccountStatus::Closed);
  auto report = m.reconcile();
  EXPECT_TRUE(report.clean()) << test::describe(report);
}

TEST(Poker, SettlementRejectedWhenGameServerDisagrees)
{
  auto h = docExample();
  h.reportedNet.insert_or_assign(carol, 78);
  EXPECT_FALSE(handSettled(test::meta(), h).ok());
  h              = docExample();
  h.reportedRake = 2;
  EXPECT_FALSE(handSettled(test::meta(), h).ok());
}

TEST(Poker, HandCantMoveChipsThePlayerDoesntHave)
{
  MemoryLedger m;
  seat(m, alice, 10); // only 10 on the table, but the hand says 50
  seat(m, bob, 100);
  seat(m, carol, 100);
  auto spec = handSettled(test::meta(), docExample());
  EXPECT_EQ(m.ledger.post(*spec.value).result, PostingResult::InsufficientFunds);
}

TEST(Poker, WaitlistToSeatAndRestore)
{
  MemoryLedger m;
  m.fund(alice, 100);
  ASSERT_EQ(
    m.ledger
      .post(waitlistReserved(test::meta(),
                             test::request<PokerWaitlistReservedValidator>(
                               R"({"player_id":1,"idempotency_key":"wr","waitlist_entry_id":"w1","funds":{"money_type_id":1,"currency_id":978,"amount":60}})")))
      .result,
    PostingResult::Posted);
  EXPECT_EQ(m.available(alice), 40);
  ASSERT_EQ(m.ledger.post(boughtIn(test::meta(), alice, kEur, "w1", "t9", "seat")).result, PostingResult::Posted);
  EXPECT_EQ(m.balance(inPlay(alice, "t9")), 60);
  EXPECT_EQ(test::statusOf(m.account(playerKey(AccountType::PlayerInWaitlist, alice, kEur, "w1"))), AccountStatus::Closed);

  // Game server crash: the API restart returns hanging chips, once per restore run.
  ASSERT_EQ(m.ledger.post(restored(test::meta(UpdateBalanceReason::MaintenanceRestore), restoreOf(alice, "t9", "run-1"))).result, PostingResult::Posted);
  EXPECT_EQ(m.available(alice), 100);
  EXPECT_EQ(m.ledger.post(restored(test::meta(UpdateBalanceReason::MaintenanceRestore), restoreOf(alice, "t9", "run-1"))).result, PostingResult::AlreadyPosted);
  EXPECT_EQ(m.ledger.post(restored(test::meta(UpdateBalanceReason::MaintenanceRestore), restoreOf(alice, "t9", "run-2"))).result,
            PostingResult::PreconditionFailed)
    << "already closed";
}

TEST(Poker, WaitlistReturn)
{
  MemoryLedger m;
  m.fund(alice, 100);
  ASSERT_EQ(
    m.ledger
      .post(waitlistReserved(test::meta(),
                             test::request<PokerWaitlistReservedValidator>(
                               R"({"player_id":1,"idempotency_key":"wr","waitlist_entry_id":"w2","funds":{"money_type_id":1,"currency_id":978,"amount":30}})")))
      .result,
    PostingResult::Posted);
  ASSERT_EQ(
    m.ledger
      .post(waitlistReturned(test::meta(),
                             test::request<PokerWaitlistReturnedValidator>(
                               R"({"player_id":1,"idempotency_key":"wret","money_config":{"money_type_id":1,"currency_id":978},"waitlist_entry_id":"w2"})")))
      .result,
    PostingResult::Posted);
  EXPECT_EQ(m.available(alice), 100);
}
