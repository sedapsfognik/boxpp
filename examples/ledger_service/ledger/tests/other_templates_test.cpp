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
    ASSERT_EQ(m.ledger
                .post(tournaments::registerPlayer(test::meta(),
                                                  p,
                                                  "T1",
                                                  Funds{
                                                    .unit   = kEur,
                                                    .amount = 10,
                                                  },
                                                  Funds{
                                                    .unit   = kEur,
                                                    .amount = 1,
                                                  }))
                .result,
              PostingResult::Posted);
  }
  AccountKey pool = houseKey(AccountType::TournamentPool, kEur, "T1");
  EXPECT_EQ(m.balance(pool), 30);
  EXPECT_EQ(m.balance(houseKey(AccountType::HouseFeeIncome, kEur, "0")), 3);

  // Player 3 unregisters: buy-in and fee back.
  ASSERT_EQ(m.ledger
              .post(tournaments::unregisterPlayer(test::meta(),
                                                  3,
                                                  "T1",
                                                  Funds{
                                                    .unit   = kEur,
                                                    .amount = 10,
                                                  },
                                                  Funds{
                                                    .unit   = kEur,
                                                    .amount = 1,
                                                  }))
              .result,
            PostingResult::Posted);
  EXPECT_EQ(m.available(3), 11);

  // Guarantee of 50: the house tops up the overlay.
  ASSERT_EQ(m.ledger
              .post(tournaments::overlay(test::meta(),
                                         "T1",
                                         Funds{
                                           .unit   = kEur,
                                           .amount = 30,
                                         }))
              .result,
            PostingResult::Posted);
  EXPECT_EQ(m.balance(houseKey(AccountType::HouseOverlayExpense, kEur)), -30);

  ASSERT_EQ(m.ledger
              .post(tournaments::awardPrize(test::meta(),
                                            1,
                                            "T1",
                                            Funds{
                                              .unit   = kEur,
                                              .amount = 35,
                                            },
                                            false))
              .result,
            PostingResult::Posted);
  // Closing the pool with money left in it is refused (invariant I7).
  EXPECT_EQ(m.ledger
              .post(tournaments::awardPrize(test::meta(),
                                            2,
                                            "T1",
                                            Funds{
                                              .unit   = kEur,
                                              .amount = 10,
                                            },
                                            true))
              .result,
            PostingResult::PreconditionFailed);
  ASSERT_EQ(m.ledger
              .post(tournaments::awardPrize(test::meta(),
                                            2,
                                            "T1",
                                            Funds{
                                              .unit   = kEur,
                                              .amount = 15,
                                            },
                                            true))
              .result,
            PostingResult::Posted);
  EXPECT_FALSE(m.account(pool)->open);
  EXPECT_EQ(m.available(1), 35); // paid 11 to register, won 35
  EXPECT_TRUE(m.reconcile().clean());
}

TEST(Promo, CreditsCompensationPayrollP2PAndManagedFloat)
{
  MemoryLedger m;
  ASSERT_EQ(m.ledger
              .post(promo::credit(test::meta(),
                                  1,
                                  "daily",
                                  Funds{
                                    .unit   = kEur,
                                    .amount = 10,
                                  },
                                  "d1"))
              .result,
            PostingResult::Posted);
  ASSERT_EQ(m.ledger
              .post(promo::compensation(test::meta(),
                                        1,
                                        Funds{
                                          .unit   = kEur,
                                          .amount = 5,
                                        },
                                        "c1"))
              .result,
            PostingResult::Posted);
  ASSERT_EQ(m.ledger
              .post(promo::payroll(test::meta(),
                                   1,
                                   Funds{
                                     .unit   = kEur,
                                     .amount = 20,
                                   },
                                   "pay1"))
              .result,
            PostingResult::Posted);
  ASSERT_EQ(m.ledger
              .post(promo::payroll(test::meta(),
                                   1,
                                   Funds{
                                     .unit   = kEur,
                                     .amount = -3,
                                   },
                                   "pay2"))
              .result,
            PostingResult::Posted);
  ASSERT_EQ(m.ledger
              .post(promo::managedFloat(test::meta(),
                                        1,
                                        Funds{
                                          .unit   = kEur,
                                          .amount = 8,
                                        },
                                        "mf"))
              .result,
            PostingResult::Posted);
  EXPECT_EQ(m.available(1), 40);

  // P2P is one entry with one edge between the two players.
  auto out = m.ledger.post(promo::p2pTransfer(test::meta(),
                                              1,
                                              2,
                                              Funds{
                                                .unit   = kEur,
                                                .amount = 15,
                                              },
                                              "p2p-1"));
  ASSERT_EQ(out.result, PostingResult::Posted);
  EXPECT_EQ(out.transfers.size(), 1u);
  EXPECT_EQ(m.available(2), 15);
  EXPECT_EQ(m.balance(houseKey(AccountType::HouseBonusExpense, kEur, "daily")), -10);
  EXPECT_EQ(m.balance(houseKey(AccountType::HousePayrollExpense, kEur)), -17);
}

TEST(Ops, ManualAdjustmentNeedsActorAndComment)
{
  MemoryLedger m;
  EXPECT_EQ(m.ledger
              .post(ops::manualAdjustment(test::meta(),
                                          1,
                                          Funds{
                                            .unit   = kEur,
                                            .amount = 10,
                                          },
                                          "m1"))
              .result,
            PostingResult::Invalid);
  auto out = m.ledger.post(ops::manualAdjustment(test::staff(),
                                                 1,
                                                 Funds{
                                                   .unit   = kEur,
                                                   .amount = 10,
                                                 },
                                                 "m1"));
  ASSERT_EQ(out.result, PostingResult::Posted);
  EXPECT_EQ(m.entry(out.entryId)->actor, "admin:7");
  ASSERT_EQ(m.ledger
              .post(ops::manualAdjustment(test::staff(),
                                          1,
                                          Funds{
                                            .unit   = kEur,
                                            .amount = -4,
                                          },
                                          "m2"))
              .result,
            PostingResult::Posted);
  EXPECT_EQ(m.available(1), 6);
  EXPECT_EQ(m.ledger
              .post(ops::manualAdjustment(test::staff(),
                                          1,
                                          Funds{
                                            .unit   = kEur,
                                            .amount = -7,
                                          },
                                          "m3"))
              .result,
            PostingResult::InsufficientFunds);
}

TEST(Ops, OpeningBalancesForEveryBucket)
{
  MemoryLedger m;
  ASSERT_EQ(m.ledger
              .post(ops::openingBalance(test::meta(),
                                        playerKey(AccountType::PlayerAvailable, 1, kEur),
                                        Funds{
                                          .unit   = kEur,
                                          .amount = 100,
                                        }))
              .result,
            PostingResult::Posted);
  ASSERT_EQ(m.ledger
              .post(ops::openingBalance(test::meta(),
                                        playerKey(AccountType::PlayerInPlay, 1, kEur, "t1"),
                                        Funds{
                                          .unit   = kEur,
                                          .amount = 40,
                                        }))
              .result,
            PostingResult::Posted);
  EXPECT_EQ(m.ledger
              .post(ops::openingBalance(test::meta(),
                                        playerKey(AccountType::PlayerAvailable, 1, kEur),
                                        Funds{
                                          .unit   = kEur,
                                          .amount = 100,
                                        }))
              .result,
            PostingResult::AlreadyPosted)
    << "one opening balance per account";
  EXPECT_EQ(m.balance(houseKey(AccountType::MigrationOpening, kEur)), -140);
}
