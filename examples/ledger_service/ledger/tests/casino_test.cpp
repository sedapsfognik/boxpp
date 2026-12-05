#include "ledger/templates/casino.h"
#include "test_support.h"

#include <thread>

#include <gtest/gtest.h>

using namespace ledger;
using namespace ledger::chart;
using namespace ledger::templates::casino;
using ledger::test::kEur;
using ledger::test::MemoryLedger;

namespace
{

const OwnerId P          = 1;
const std::string kBonus = "b-uuid-1";

AccountKey locked()
{
  return playerKey(acct::PlayerBonusLocked, P, kEur, kBonus);
}
AccountKey restricted()
{
  return playerKey(acct::PlayerRestricted, P, kEur, kBonus);
}
AccountKey wagered()
{
  return playerKey(acct::BonusWagered, P, wagerUnit(kEur), kBonus);
}
AccountKey required()
{
  return playerKey(acct::BonusWagerRequired, P, wagerUnit(kEur), kBonus);
}
AccountKey clearing()
{
  return houseKey(acct::CasinoAggregatorClearing, kEur, "slotegrator");
}
AccountKey forfeited()
{
  return houseKey(acct::HouseBonusForfeit, kEur);
}

void activate(MemoryLedger& m, Amount bonus, Amount requirement, Amount restrictedAmount = 0)
{
  ActivateArgs a{ { P, kEur, kBonus }, "welcome", bonus, requirement, restrictedAmount };
  auto out = m.ledger.post(bonusActivate(test::meta(), a));
  ASSERT_EQ(out.result, PostResult::Posted) << out.message;
}

PostOutcome placeBet(MemoryLedger& m, Amount stake, const std::string& tx, Amount cap = -1, Amount maxWager = 0)
{
  BetArgs b;
  b.player               = P;
  b.unit                 = kEur;
  b.aggregator           = "slotegrator";
  b.roundId              = "round-" + tx;
  b.aggregatorTxId       = tx;
  b.stake                = stake;
  b.bonusId              = kBonus;
  b.completionCashoutCap = cap;
  b.maxWageringBet       = maxWager;
  return m.ledger.post(bet(test::meta(), b));
}

PostOutcome
placeWin(MemoryLedger& m, Amount real, Amount bonusPart, const std::string& tx, ClosedBonusRoute route = ClosedBonusRoute::Dead, Amount headroom = -1)
{
  WinArgs w;
  w.player            = P;
  w.unit              = kEur;
  w.aggregator        = "slotegrator";
  w.roundId           = "round-" + tx;
  w.aggregatorTxId    = tx;
  w.realAmount        = real;
  w.bonusAmount       = bonusPart;
  w.bonusId           = kBonus;
  w.ifClosed          = route;
  w.completedHeadroom = headroom;
  return m.ledger.post(win(test::meta(), w));
}

} // namespace

TEST(Casino, ActivationBooksBonusMoneyAndTheRequirement)
{
  MemoryLedger m;
  m.fund(P, 100);
  activate(m, 50, 1500, 100);
  EXPECT_EQ(m.ledger.balanceOf(locked()), 50);
  EXPECT_EQ(m.ledger.balanceOf(houseKey(acct::HouseBonusExpense, kEur, "welcome")), -50);
  EXPECT_EQ(m.ledger.balanceOf(required()), -1500) << "WAGER unit, not money";
  EXPECT_EQ(m.ledger.balanceOf(restricted()), 100);
  EXPECT_EQ(m.available(P), 0);
  auto report = m.reconcile();
  EXPECT_TRUE(report.clean()) << test::describe(report);
}

TEST(Casino, BetWithoutBonusDebitsAvailable)
{
  MemoryLedger m;
  m.fund(P, 20);
  BetArgs b;
  b.player         = P;
  b.unit           = kEur;
  b.aggregator     = "slotegrator";
  b.roundId        = "r";
  b.aggregatorTxId = "tx0";
  b.stake          = 15;
  ASSERT_EQ(m.ledger.post(bet(test::meta(), b)).result, PostResult::Posted);
  EXPECT_EQ(m.available(P), 5);
  b.aggregatorTxId = "tx1";
  EXPECT_EQ(m.ledger.post(bet(test::meta(), b)).result, PostResult::InsufficientFunds);
}

TEST(Casino, SpendsRealThenRestrictedThenBonusAndCountsOnlyBonusTowardsWagering)
{
  MemoryLedger m;
  m.fund(P, 30);
  activate(m, 100, 1000, 20); // available 10, restricted 20, bonus 100
  auto out = placeBet(m, 50, "tx1");
  ASSERT_EQ(out.result, PostResult::Posted) << out.message;
  EXPECT_EQ(m.available(P), 0);
  EXPECT_EQ(m.ledger.balanceOf(restricted()), 0);
  EXPECT_EQ(m.ledger.balanceOf(locked()), 80);
  EXPECT_EQ(m.ledger.balanceOf(wagered()), 20);
  EXPECT_EQ(m.ledger.balanceOf(clearing()), 50);
  // Per-bet cap on the wagering contribution.
  ASSERT_EQ(placeBet(m, 30, "tx2", -1, 10).result, PostResult::Posted);
  EXPECT_EQ(m.ledger.balanceOf(wagered()), 30);
  // More than the bonus holds.
  EXPECT_EQ(placeBet(m, 51, "tx3").result, PostResult::InsufficientFunds);
}

TEST(Casino, BetThatMeetsTheRequirementCompletesTheBonusInTheSameEntry)
{
  MemoryLedger m;
  m.fund(P, 100);
  activate(m, 100, 60, 100);                                        // requirement 60 WAGER, restricted 100
  ASSERT_EQ(placeBet(m, 40, "tx1", 30).result, PostResult::Posted); // from restricted: no wagering
  EXPECT_EQ(m.ledger.balanceOf(wagered()), 0);
  ASSERT_EQ(placeBet(m, 60, "tx2", 30).result, PostResult::Posted); // 60 restricted
  ASSERT_EQ(placeBet(m, 50, "tx3", 30).result, PostResult::Posted); // 50 bonus → wagered 50
  EXPECT_FALSE(m.ledger.account(locked()) && !m.ledger.account(locked())->open);

  auto out = placeBet(m, 10, "tx4", 30); // wagered 60: requirement met by this bet
  ASSERT_EQ(out.result, PostResult::Posted) << out.message;
  // Bonus left 100-50-10 = 40 → 30 paid to real money (cap), 10 forfeited; accounts closed.
  EXPECT_EQ(m.available(P), 30);
  EXPECT_EQ(m.ledger.balanceOf(forfeited()), 10);
  EXPECT_EQ(m.ledger.balanceOf(locked()), 0);
  EXPECT_FALSE(m.ledger.account(locked())->open);
  EXPECT_FALSE(m.ledger.account(restricted())->open);
  EXPECT_EQ(m.ledger.balanceOf(wagered()), 60);

  // Late win on a round played with bonus money: the bonus is completed, so the bonus part goes
  // to real money up to the remaining headroom; the rest is forfeited.
  ASSERT_EQ(placeWin(m, 5, 20, "w1", ClosedBonusRoute::Completed, 15).result, PostResult::Posted);
  EXPECT_EQ(m.available(P), 30 + 5 + 15);
  EXPECT_EQ(m.ledger.balanceOf(forfeited()), 15);
  auto report = m.reconcile();
  EXPECT_TRUE(report.clean()) << test::describe(report);
}

TEST(Casino, WinsWhileWageringGoToTheBonusAndDeadBonusWinsAreForfeited)
{
  MemoryLedger m;
  activate(m, 100, 1000);
  ASSERT_EQ(placeBet(m, 10, "b1").result, PostResult::Posted);
  ASSERT_EQ(placeWin(m, 0, 25, "w1").result, PostResult::Posted);
  EXPECT_EQ(m.ledger.balanceOf(locked()), 115);

  ASSERT_EQ(m.ledger.post(bonusEnd(test::meta(), { P, kEur, kBonus }, "expired")).result, PostResult::Posted);
  EXPECT_EQ(m.ledger.balanceOf(forfeited()), 115);
  EXPECT_EQ(m.ledger.post(bonusEnd(test::meta(), { P, kEur, kBonus }, "expired")).result, PostResult::AlreadyPosted);

  ASSERT_EQ(placeWin(m, 0, 7, "w2", ClosedBonusRoute::Dead).result, PostResult::Posted);
  EXPECT_EQ(m.ledger.balanceOf(forfeited()), 122);
  EXPECT_EQ(m.available(P), 0);
}

TEST(Casino, RefundReversesTheBetIncludingItsWageringContribution)
{
  MemoryLedger m;
  activate(m, 100, 1000);
  auto out = placeBet(m, 40, "b1");
  ASSERT_EQ(out.result, PostResult::Posted);
  EXPECT_EQ(m.ledger.balanceOf(wagered()), 40);
  ASSERT_EQ(m.ledger.reverse(out.entryId, 50, "casino").result, PostResult::Posted);
  EXPECT_EQ(m.ledger.balanceOf(locked()), 100);
  EXPECT_EQ(m.ledger.balanceOf(wagered()), 0);
  EXPECT_EQ(m.ledger.balanceOf(clearing()), 0);
}

TEST(Casino, ResentCallbackPostsOnce)
{
  MemoryLedger m;
  activate(m, 100, 1000);
  ASSERT_EQ(placeBet(m, 40, "dup").result, PostResult::Posted);
  EXPECT_EQ(placeBet(m, 40, "dup").result, PostResult::AlreadyPosted);
  EXPECT_EQ(placeBet(m, 41, "dup").result, PostResult::IdempotencyConflict);
  EXPECT_EQ(m.ledger.balanceOf(locked()), 60);
}

TEST(Casino, ConcurrentBetsCompleteTheBonusExactlyOnce)
{
  MemoryLedger m;
  activate(m, 1000, 100);
  std::vector<std::thread> threads;
  for (int t = 0; t < 8; ++t)
  {
    threads.emplace_back(
      [&, t]
      {
        for (int i = 0; i < 10; ++i)
          placeBet(m, 5, "c" + std::to_string(t) + "-" + std::to_string(i));
      });
  }
  for (auto& th : threads)
    th.join();
  // Exactly one completion: the bonus account is closed and the money is conserved.
  EXPECT_FALSE(m.ledger.account(locked())->open);
  EXPECT_EQ(m.ledger.balanceOf(wagered()), 100);
  EXPECT_EQ(m.available(P) + m.ledger.balanceOf(clearing()) + m.ledger.balanceOf(forfeited()), 1000);
  auto report = m.reconcile();
  EXPECT_TRUE(report.clean()) << test::describe(report);
}
