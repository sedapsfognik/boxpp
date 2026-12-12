#include "ledger/templates/other.h"
#include "test_support.h"

#include <gtest/gtest.h>

using namespace ledger;
using namespace ledger::chart;
using namespace ledger::templates;
using ledger::test::kEur;
using ledger::test::MemoryLedger;

namespace
{
const Unit kChips{
  .moneyType = MoneyType::TournamentChips,
  .currency  = Currency::TournamentChip,
};

Funds eur(Amount amount)
{
  return Funds{
    .unit   = kEur,
    .amount = amount,
  };
}
} // namespace

TEST(Tournaments, PoolIsHeldForPlayersAndEndsAtZero)
{
  MemoryLedger m;
  for (OwnerId p = 1; p <= 3; ++p)
  {
    m.fund(p, 11);
    const tournament::BuyInArgs buyIn{
      .player       = p,
      .tournamentId = "T1",
      .buyIn        = eur(10),
      .fee          = eur(1),
      .session      = "T1-table",
      .chips =
        Funds{
          .unit   = kChips,
          .amount = 100,
        },
      .idempotencyKey = "t1-buy-in-" + std::to_string(p),
    };
    ASSERT_EQ(m.ledger.post(tournament::boughtIn(test::meta(UpdateBalanceReason::BuyIn), buyIn)).result, PostingResult::Posted);
  }
  const AccountKey pool = houseKey(AccountType::TournamentPool, kEur, "T1");
  EXPECT_EQ(m.balance(pool), 30);
  EXPECT_EQ(m.balance(houseKey(AccountType::HouseFeeIncome, kEur, "0")), 3);

  // Player 3 is refunded: buy-in and fee back, chips burned.
  const tournament::RefundArgs refund{
    .player         = 3,
    .tournamentId   = "T1",
    .buyIn          = eur(10),
    .fee            = eur(1),
    .chipUnit       = kChips,
    .session        = "T1-table",
    .idempotencyKey = "t1-refund-3",
  };
  ASSERT_EQ(m.ledger.post(tournament::refunded(test::meta(UpdateBalanceReason::TournamentLogicErrorRestore), refund)).result, PostingResult::Posted);
  EXPECT_EQ(m.available(3), 11);

  // A prize of 15 from the pool of 20 (an overlay is in compat_test); the close takes the rest.
  const tournament::PrizeArgs prize{
    .player       = 1,
    .tournamentId = "T1",
    .place        = "1",
    .funds        = eur(15),
  };
  ASSERT_EQ(m.ledger.post(tournament::prizeAwarded(test::meta(UpdateBalanceReason::AwardTournamentPrizes), prize)).result, PostingResult::Posted);
  EXPECT_EQ(m.balance(pool), 5);

  // Closing with chips still in play is refused; after the cashouts the pool's rest goes to the house.
  EXPECT_EQ(m.ledger.post(tournament::closed(test::meta(UpdateBalanceReason::TournamentClosed), kEur, kChips, "T1")).result, PostingResult::PreconditionFailed);
  for (OwnerId p = 1; p <= 2; ++p)
  {
    ASSERT_EQ(
      m.ledger.post(tournament::cashedOut(test::meta(UpdateBalanceReason::TournamentCashout), p, kChips, "T1", "T1-table", "t1-out-" + std::to_string(p)))
        .result,
      PostingResult::Posted);
  }
  ASSERT_EQ(m.ledger.post(tournament::closed(test::meta(UpdateBalanceReason::TournamentClosed), kEur, kChips, "T1")).result, PostingResult::Posted);
  EXPECT_FALSE(m.account(pool)->open);
  EXPECT_EQ(m.balance(houseKey(AccountType::HouseFeeIncome, kEur, "0")), 2 + 5);
  EXPECT_EQ(m.available(1), 15); // paid 11 to register, won 15
  EXPECT_TRUE(m.reconcile().clean());
}

TEST(Promo, CreditsCompensationPayrollP2PAndManagedFloat)
{
  MemoryLedger m;
  ASSERT_EQ(m.ledger
              .post(promo::credited(test::meta(),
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
              .post(compensation::paid(test::meta(),
                                       1,
                                       Funds{
                                         .unit   = kEur,
                                         .amount = 5,
                                       },
                                       "c1"))
              .result,
            PostingResult::Posted);
  ASSERT_EQ(m.ledger
              .post(payroll::paid(test::meta(),
                                  1,
                                  Funds{
                                    .unit   = kEur,
                                    .amount = 20,
                                  },
                                  "pay1"))
              .result,
            PostingResult::Posted);
  ASSERT_EQ(m.ledger
              .post(payroll::paid(test::meta(),
                                  1,
                                  Funds{
                                    .unit   = kEur,
                                    .amount = -3,
                                  },
                                  "pay2"))
              .result,
            PostingResult::Posted);
  ASSERT_EQ(m.ledger
              .post(managed::toppedUp(test::meta(),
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
  auto out = m.ledger.post(p2p::transferred(test::meta(),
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
              .post(balance::adjusted(test::meta(),
                                      1,
                                      Funds{
                                        .unit   = kEur,
                                        .amount = 10,
                                      },
                                      "m1"))
              .result,
            PostingResult::Invalid);
  auto out = m.ledger.post(balance::adjusted(test::staff(),
                                             1,
                                             Funds{
                                               .unit   = kEur,
                                               .amount = 10,
                                             },
                                             "m1"));
  ASSERT_EQ(out.result, PostingResult::Posted);
  const auto entry = m.entry(out.entryId);
  ASSERT_TRUE(entry);
  EXPECT_EQ(test::plain(entry->actor()), "admin:7");
  ASSERT_EQ(m.ledger
              .post(balance::adjusted(test::staff(),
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
              .post(balance::adjusted(test::staff(),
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
              .post(balance::opened(test::meta(),
                                    playerKey(AccountType::PlayerAvailable, 1, kEur),
                                    Funds{
                                      .unit   = kEur,
                                      .amount = 100,
                                    }))
              .result,
            PostingResult::Posted);
  ASSERT_EQ(m.ledger
              .post(balance::opened(test::meta(),
                                    playerKey(AccountType::PlayerInPlay, 1, kEur, "t1"),
                                    Funds{
                                      .unit   = kEur,
                                      .amount = 40,
                                    }))
              .result,
            PostingResult::Posted);
  EXPECT_EQ(m.ledger
              .post(balance::opened(test::meta(),
                                    playerKey(AccountType::PlayerAvailable, 1, kEur),
                                    Funds{
                                      .unit   = kEur,
                                      .amount = 100,
                                    }))
              .result,
            PostingResult::AlreadyPosted)
    << "one opening balance per account";
  EXPECT_EQ(m.balance(houseKey(AccountType::HouseOpeningBalance, kEur)), -140);
}
