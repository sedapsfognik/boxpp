#include "ledger/templates/poker.h"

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

const OwnerId A = 1, B = 2, C = 3;

AccountKey inPlay(OwnerId p, const std::string& table = "t1")
{
  return playerKey(AccountType::PlayerInPlay, p, kEur, table);
}

void seat(MemoryLedger& m, OwnerId p, Amount chips, const std::string& table = "t1")
{
  m.fund(p, chips);
  auto out = m.ledger.post(boughtIn(test::meta(),
                                    p,
                                    table,
                                    Funds{
                                      .unit   = kEur,
                                      .amount = chips,
                                    },
                                    "buyin:" + table + ":" + std::to_string(p)));
  ASSERT_EQ(out.result, PostingResult::Posted) << out.message;
}

HandSettlementArgs docExample()
{
  // Appendix F §F.2: pot 80, A put in 50, B put in 30, C wins, rake 3.
  HandSettlementArgs h;
  h.tableId      = "t1";
  h.handId       = "h1";
  h.unit         = kEur;
  h.pots         = {Pot{3, {{A, 50}, {B, 30}}, {{C, 1}}}};
  h.reportedNet  = {{A, -50}, {B, -30}, {C, 77}};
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
  std::map<std::pair<OwnerId, std::optional<OwnerId>>, Amount> edges;
  for (const auto& e : a.edges)
  {
    edges[{e.fromPlayer, e.toPlayer}] += e.amount;
  }
  EXPECT_EQ((edges[{A, std::nullopt}]), 2);
  EXPECT_EQ((edges[{B, std::nullopt}]), 1);
  EXPECT_EQ((edges[{A, C}]), 48);
  EXPECT_EQ((edges[{B, C}]), 29);
  EXPECT_EQ(a.net.at(A), -50);
  EXPECT_EQ(a.net.at(B), -30);
  EXPECT_EQ(a.net.at(C), 77);
  EXPECT_EQ(a.rake, 3);
}

TEST(HandAllocation, SidePotsAreAllocatedSeparately)
{
  // A all-in 20; B and C 50 each. A wins the main pot (rake 3), B wins the side pot.
  HandSettlementArgs h;
  h.tableId = "t1";
  h.handId  = "h2";
  h.unit    = kEur;
  h.pots    = {Pot{3, {{A, 20}, {B, 20}, {C, 20}}, {{A, 1}}}, Pot{0, {{B, 30}, {C, 30}}, {{B, 1}}}};
  auto r    = allocateHand(h);
  ASSERT_TRUE(r.ok()) << r.error;
  EXPECT_EQ(r.value->net.at(A), 37);
  EXPECT_EQ(r.value->net.at(B), 10);
  EXPECT_EQ(r.value->net.at(C), -50);
  for (const auto& e : r.value->edges)
  {
    if (e.toPlayer == B)
    {
      EXPECT_EQ(e.pot, 1u) << "B only wins from the side pot";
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
  h.pots    = {Pot{1, {{A, 50}, {B, 50}}, {{A, 1}, {B, 1}}}};
  auto r1 = allocateHand(h), r2 = allocateHand(h);
  ASSERT_TRUE(r1.ok());
  ASSERT_EQ(r1.value->edges.size(), r2.value->edges.size());
  for (std::size_t i = 0; i < r1.value->edges.size(); ++i)
  {
    EXPECT_EQ(r1.value->edges[i].amount, r2.value->edges[i].amount);
  }
  EXPECT_EQ(r1.value->net.at(A) + r1.value->net.at(B), -1);
}

TEST(HandAllocation, RejectsInconsistentInput)
{
  auto h         = docExample();
  h.pots[0].rake = 81;
  EXPECT_FALSE(allocateHand(h).ok());
  h = docExample();
  h.pots[0].winners.clear();
  EXPECT_FALSE(allocateHand(h).ok());
  h = docExample();
  h.pots[0].contributions.push_back({A, 1});
  EXPECT_FALSE(allocateHand(h).ok()) << "player contributes twice";
  h                                 = docExample();
  h.pots[0].contributions[0].amount = 0;
  EXPECT_FALSE(allocateHand(h).ok());
  h = docExample();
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
  seat(m, A, 100);
  seat(m, B, 100);
  seat(m, C, 100);
  EXPECT_EQ(m.available(A), 0);

  auto spec = handSettled(test::meta(UpdateBalanceReason::WinLoss), docExample());
  ASSERT_TRUE(spec.ok()) << spec.error;
  auto out = m.ledger.post(*spec.value);
  ASSERT_EQ(out.result, PostingResult::Posted) << out.message;
  EXPECT_EQ(m.balance(inPlay(A)), 50);
  EXPECT_EQ(m.balance(inPlay(B)), 70);
  EXPECT_EQ(m.balance(inPlay(C)), 177);
  EXPECT_EQ(m.balance(houseKey(AccountType::HouseRake, kEur, templates::shardOf("h1", 16))), 3);

  // The entry records who paid whom, per pot, and links table and hand; then each raked
  // player's rake points (exact here: rake x 10^6), which carry no pot.
  auto e = m.entry(out.entryId);
  ASSERT_EQ(e->transfers.size(), 6u);
  for (std::size_t i = 0; i < 4; ++i)
  {
    EXPECT_EQ(e->transfers[i].groupRef, "0");
  }
  for (std::size_t i = 4; i < 6; ++i)
  {
    EXPECT_EQ(e->transfers[i].groupRef, std::nullopt);
  }
  const Unit points = *rakePointsUnit(kEur);
  Amount issued     = 0;
  for (OwnerId p : {A, B, C})
  {
    issued += m.balance(playerKey(AccountType::PlayerRakePoints, p, points));
  }
  EXPECT_EQ(issued, 3 * kRakePointsPerMinor);
  EXPECT_EQ(m.entriesByLink(Link{LinkType::GameRound, "h1"}).size(), 1u);
  EXPECT_EQ(m.ledger.post(*spec.value).result, PostingResult::AlreadyPosted) << "a resent hand result posts nothing";

  ASSERT_EQ(m.ledger.post(cashedOut(test::meta(), C, kEur, "t1", "co:C")).result, PostingResult::Posted);
  EXPECT_EQ(m.available(C), 177);
  EXPECT_FALSE(m.account(inPlay(C))->open);
  auto report = m.reconcile();
  EXPECT_TRUE(report.clean()) << test::describe(report);
}

TEST(Poker, SettlementRejectedWhenGameServerDisagrees)
{
  auto h           = docExample();
  h.reportedNet[C] = 78;
  EXPECT_FALSE(handSettled(test::meta(), h).ok());
  h              = docExample();
  h.reportedRake = 2;
  EXPECT_FALSE(handSettled(test::meta(), h).ok());
}

TEST(Poker, HandCantMoveChipsThePlayerDoesntHave)
{
  MemoryLedger m;
  seat(m, A, 10); // only 10 on the table, but the hand says 50
  seat(m, B, 100);
  seat(m, C, 100);
  auto spec = handSettled(test::meta(), docExample());
  EXPECT_EQ(m.ledger.post(*spec.value).result, PostingResult::InsufficientFunds);
}

TEST(Poker, WaitlistToSeatAndRestore)
{
  MemoryLedger m;
  m.fund(A, 100);
  ASSERT_EQ(m.ledger
              .post(waitlistReserved(test::meta(),
                                     A,
                                     "w1",
                                     Funds{
                                       .unit   = kEur,
                                       .amount = 60,
                                     },
                                     "wr"))
              .result,
            PostingResult::Posted);
  EXPECT_EQ(m.available(A), 40);
  ASSERT_EQ(m.ledger.post(boughtIn(test::meta(), A, kEur, "w1", "t9", "seat")).result, PostingResult::Posted);
  EXPECT_EQ(m.balance(inPlay(A, "t9")), 60);
  EXPECT_FALSE(m.account(playerKey(AccountType::PlayerInWaitlist, A, kEur, "w1"))->open);

  // Game server crash: the API restart returns hanging chips, once per restore run.
  ASSERT_EQ(m.ledger.post(restored(test::meta(UpdateBalanceReason::MaintenanceRestore), inPlay(A, "t9"), "run-1")).result, PostingResult::Posted);
  EXPECT_EQ(m.available(A), 100);
  EXPECT_EQ(m.ledger.post(restored(test::meta(UpdateBalanceReason::MaintenanceRestore), inPlay(A, "t9"), "run-1")).result, PostingResult::AlreadyPosted);
  EXPECT_EQ(m.ledger.post(restored(test::meta(UpdateBalanceReason::MaintenanceRestore), inPlay(A, "t9"), "run-2")).result, PostingResult::PreconditionFailed)
    << "already closed";
}

TEST(Poker, WaitlistReturn)
{
  MemoryLedger m;
  m.fund(A, 100);
  ASSERT_EQ(m.ledger
              .post(waitlistReserved(test::meta(),
                                     A,
                                     "w2",
                                     Funds{
                                       .unit   = kEur,
                                       .amount = 30,
                                     },
                                     "wr"))
              .result,
            PostingResult::Posted);
  ASSERT_EQ(m.ledger.post(waitlistReturned(test::meta(), A, kEur, "w2", "wret")).result, PostingResult::Posted);
  EXPECT_EQ(m.available(A), 100);
}
