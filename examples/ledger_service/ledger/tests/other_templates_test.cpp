#include "ledger/templates/other.h"
#include "test_support.h"

#include <gtest/gtest.h>

using namespace ledger;
using namespace ledger::chart;
using namespace ledger::templates;
using ledger::test::kEur;
using ledger::test::MemoryLedger;

TEST(Tournaments, PoolIsHeldForPlayersAndEndsAtZero)
{
  MemoryLedger m;
  for (OwnerId p = 1; p <= 3; ++p)
  {
    m.fund(p, 11);
    ASSERT_EQ(m.ledger.post(tournaments::registerPlayer(test::meta(), p, kEur, "T1", 10, 1)).result, PostResult::Posted);
  }
  AccountKey pool = houseKey(acct::TournamentPool, kEur, "T1");
  EXPECT_EQ(m.ledger.balanceOf(pool), 30);
  EXPECT_EQ(m.ledger.balanceOf(houseKey(acct::HouseFeeIncome, kEur, "0")), 3);

  // Player 3 unregisters: buy-in and fee back.
  ASSERT_EQ(m.ledger.post(tournaments::unregisterPlayer(test::meta(), 3, kEur, "T1", 10, 1)).result, PostResult::Posted);
  EXPECT_EQ(m.available(3), 11);

  // Guarantee of 50: the house tops up the overlay.
  ASSERT_EQ(m.ledger.post(tournaments::overlay(test::meta(), kEur, "T1", 30)).result, PostResult::Posted);
  EXPECT_EQ(m.ledger.balanceOf(houseKey(acct::HouseOverlayExpense, kEur)), -30);

  ASSERT_EQ(m.ledger.post(tournaments::awardPrize(test::meta(), 1, kEur, "T1", 35, false)).result, PostResult::Posted);
  // Closing the pool with money left in it is refused (invariant I7).
  EXPECT_EQ(m.ledger.post(tournaments::awardPrize(test::meta(), 2, kEur, "T1", 10, true)).result, PostResult::PreconditionFailed);
  ASSERT_EQ(m.ledger.post(tournaments::awardPrize(test::meta(), 2, kEur, "T1", 15, true)).result, PostResult::Posted);
  EXPECT_FALSE(m.ledger.account(pool)->open);
  EXPECT_EQ(m.available(1), 35); // paid 11 to register, won 35
  EXPECT_TRUE(m.reconcile().clean());
}

TEST(Promo, CreditsCompensationPayrollP2PAndManagedFloat)
{
  MemoryLedger m;
  ASSERT_EQ(m.ledger.post(promo::credit(test::meta(), 1, kEur, "daily", 10, "d1")).result, PostResult::Posted);
  ASSERT_EQ(m.ledger.post(promo::compensation(test::meta(), 1, kEur, 5, "c1")).result, PostResult::Posted);
  ASSERT_EQ(m.ledger.post(promo::payroll(test::meta(), 1, kEur, 20, "pay1")).result, PostResult::Posted);
  ASSERT_EQ(m.ledger.post(promo::payroll(test::meta(), 1, kEur, -3, "pay2")).result, PostResult::Posted);
  ASSERT_EQ(m.ledger.post(promo::managedFloat(test::meta(), 1, kEur, 8, "mf")).result, PostResult::Posted);
  EXPECT_EQ(m.available(1), 40);

  // P2P is one entry with one edge between the two players.
  auto out = m.ledger.post(promo::p2pTransfer(test::meta(), 1, 2, kEur, 15, "p2p-1"));
  ASSERT_EQ(out.result, PostResult::Posted);
  EXPECT_EQ(out.transfers.size(), 1u);
  EXPECT_EQ(m.available(2), 15);
  EXPECT_EQ(m.ledger.balanceOf(houseKey(acct::HouseBonusExpense, kEur, "daily")), -10);
  EXPECT_EQ(m.ledger.balanceOf(houseKey(acct::HousePayrollExpense, kEur)), -17);
}

TEST(Ops, ManualAdjustmentNeedsActorAndComment)
{
  MemoryLedger m;
  EXPECT_EQ(m.ledger.post(ops::manualAdjustment(test::meta(), 1, kEur, 10, "m1")).result, PostResult::Invalid);
  auto out = m.ledger.post(ops::manualAdjustment(test::staff(), 1, kEur, 10, "m1"));
  ASSERT_EQ(out.result, PostResult::Posted);
  EXPECT_EQ(m.ledger.entry(out.entryId)->actor, "admin:7");
  ASSERT_EQ(m.ledger.post(ops::manualAdjustment(test::staff(), 1, kEur, -4, "m2")).result, PostResult::Posted);
  EXPECT_EQ(m.available(1), 6);
  EXPECT_EQ(m.ledger.post(ops::manualAdjustment(test::staff(), 1, kEur, -7, "m3")).result, PostResult::InsufficientFunds);
}

TEST(Ops, OpeningBalancesForEveryBucket)
{
  MemoryLedger m;
  ASSERT_EQ(m.ledger.post(ops::openingBalance(test::meta(), playerKey(acct::PlayerAvailable, 1, kEur), 100)).result, PostResult::Posted);
  ASSERT_EQ(m.ledger.post(ops::openingBalance(test::meta(), playerKey(acct::PlayerInPlay, 1, kEur, "t1"), 40)).result, PostResult::Posted);
  EXPECT_EQ(m.ledger.post(ops::openingBalance(test::meta(), playerKey(acct::PlayerAvailable, 1, kEur), 100)).result, PostResult::AlreadyPosted)
    << "one opening balance per account";
  EXPECT_EQ(m.ledger.balanceOf(houseKey(acct::MigrationOpening, kEur)), -140);
}
