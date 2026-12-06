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
  return playerKey(AccountType::PlayerBonusLocked, P, kEur, kBonus);
}
AccountKey restricted()
{
  return playerKey(AccountType::PlayerRestricted, P, kEur, kBonus);
}
AccountKey wagered()
{
  return playerKey(AccountType::BonusWagered, P, wagerUnit(kEur), kBonus);
}
AccountKey required()
{
  return playerKey(AccountType::BonusWagerRequired, P, wagerUnit(kEur), kBonus);
}
AccountKey clearing()
{
  return houseKey(AccountType::CasinoAggregatorClearing, kEur, "slotegrator");
}
AccountKey forfeited()
{
  return houseKey(AccountType::HouseBonusForfeit, kEur);
}

void activate(MemoryLedger& m, Amount bonus, Amount requirement, Amount restrictedAmount = 0)
{
  const ActivateArgs a{
    .bonus =
      {
        .player  = P,
        .unit    = kEur,
        .bonusId = kBonus,
      },
    .campaign = "welcome",
    .bonusAmount =
      Funds{
        .unit   = kEur,
        .amount = bonus,
      },
    .wagerRequirement = requirement,
    .restrictedAmount =
      Funds{
        .unit   = kEur,
        .amount = restrictedAmount,
      },
  };
  const auto out = m.ledger.post(bonusActivate(test::meta(), a));
  ASSERT_EQ(out.result, PostingResult::Posted) << out.message;
}

PostOutcome placeBet(MemoryLedger& m, Amount stake, const std::string& tx, Amount cap = -1, Amount maxWager = 0)
{
  const BetArgs b{
    .player         = P,
    .aggregator     = "slotegrator",
    .roundId        = "round-" + tx,
    .aggregatorTxId = tx,
    .stake =
      Funds{
        .unit   = kEur,
        .amount = stake,
      },
    .bonusId              = kBonus,
    .maxWageringBet       = maxWager,
    .completionCashoutCap = cap,
  };
  return m.ledger.post(bet(test::meta(), b));
}

PostOutcome
placeWin(MemoryLedger& m, Amount real, Amount bonusPart, const std::string& tx, ClosedBonusRoute route = ClosedBonusRoute::Dead, Amount headroom = -1)
{
  const WinArgs w{
    .player         = P,
    .aggregator     = "slotegrator",
    .roundId        = "round-" + tx,
    .aggregatorTxId = tx,
    .realAmount =
      Funds{
        .unit   = kEur,
        .amount = real,
      },
    .bonusAmount =
      Funds{
        .unit   = kEur,
        .amount = bonusPart,
      },
    .bonusId           = kBonus,
    .ifClosed          = route,
    .completedHeadroom = headroom,
  };
  return m.ledger.post(win(test::meta(), w));
}

} // namespace

TEST(Casino, ActivationBooksBonusMoneyAndTheRequirement)
{
  MemoryLedger m;
  m.fund(P, 100);
  activate(m, 50, 1500, 100);
  EXPECT_EQ(m.balance(locked()), 50);
  EXPECT_EQ(m.balance(houseKey(AccountType::HouseBonusExpense, kEur, "welcome")), -50);
  EXPECT_EQ(m.balance(required()), -1500) << "WAGER unit, not money";
  EXPECT_EQ(m.balance(restricted()), 100);
  EXPECT_EQ(m.available(P), 0);
  auto report = m.reconcile();
  EXPECT_TRUE(report.clean()) << test::describe(report);
}

TEST(Casino, BetWithoutBonusDebitsAvailable)
{
  MemoryLedger m;
  m.fund(P, 20);
  const BetArgs b{
    .player         = P,
    .aggregator     = "slotegrator",
    .roundId        = "r",
    .aggregatorTxId = "tx0",
    .stake =
      Funds{
        .unit   = kEur,
        .amount = 15,
      },
  };
  ASSERT_EQ(m.ledger.post(bet(test::meta(), b)).result, PostingResult::Posted);
  EXPECT_EQ(m.available(P), 5);
  const BetArgs again{
    .player         = P,
    .aggregator     = "slotegrator",
    .roundId        = "r",
    .aggregatorTxId = "tx1",
    .stake =
      Funds{
        .unit   = kEur,
        .amount = 15,
      },
  };
  EXPECT_EQ(m.ledger.post(bet(test::meta(), again)).result, PostingResult::InsufficientFunds);
}

TEST(Casino, SpendsRealThenRestrictedThenBonusAndCountsOnlyBonusTowardsWagering)
{
  MemoryLedger m;
  m.fund(P, 30);
  activate(m, 100, 1000, 20); // available 10, restricted 20, bonus 100
  auto out = placeBet(m, 50, "tx1");
  ASSERT_EQ(out.result, PostingResult::Posted) << out.message;
  EXPECT_EQ(m.available(P), 0);
  EXPECT_EQ(m.balance(restricted()), 0);
  EXPECT_EQ(m.balance(locked()), 80);
  EXPECT_EQ(m.balance(wagered()), 20);
  EXPECT_EQ(m.balance(clearing()), 50);
  // Per-bet cap on the wagering contribution.
  ASSERT_EQ(placeBet(m, 30, "tx2", -1, 10).result, PostingResult::Posted);
  EXPECT_EQ(m.balance(wagered()), 30);
  // More than the bonus holds.
  EXPECT_EQ(placeBet(m, 51, "tx3").result, PostingResult::InsufficientFunds);
}

TEST(Casino, BetThatMeetsTheRequirementCompletesTheBonusInTheSameEntry)
{
  MemoryLedger m;
  m.fund(P, 100);
  activate(m, 100, 60, 100);                                           // requirement 60 WAGER, restricted 100
  ASSERT_EQ(placeBet(m, 40, "tx1", 30).result, PostingResult::Posted); // from restricted: no wagering
  EXPECT_EQ(m.balance(wagered()), 0);
  ASSERT_EQ(placeBet(m, 60, "tx2", 30).result, PostingResult::Posted); // 60 restricted
  ASSERT_EQ(placeBet(m, 50, "tx3", 30).result, PostingResult::Posted); // 50 bonus → wagered 50
  EXPECT_FALSE(m.account(locked()) && !m.account(locked())->open);

  auto out = placeBet(m, 10, "tx4", 30); // wagered 60: requirement met by this bet
  ASSERT_EQ(out.result, PostingResult::Posted) << out.message;
  // Bonus left 100-50-10 = 40 → 30 paid to real money (cap), 10 forfeited; accounts closed.
  EXPECT_EQ(m.available(P), 30);
  EXPECT_EQ(m.balance(forfeited()), 10);
  EXPECT_EQ(m.balance(locked()), 0);
  EXPECT_FALSE(m.account(locked())->open);
  EXPECT_FALSE(m.account(restricted())->open);
  EXPECT_EQ(m.balance(wagered()), 60);

  // Late win on a round played with bonus money: the bonus is completed, so the bonus part goes
  // to real money up to the remaining headroom; the rest is forfeited.
  ASSERT_EQ(placeWin(m, 5, 20, "w1", ClosedBonusRoute::Completed, 15).result, PostingResult::Posted);
  EXPECT_EQ(m.available(P), 30 + 5 + 15);
  EXPECT_EQ(m.balance(forfeited()), 15);
  auto report = m.reconcile();
  EXPECT_TRUE(report.clean()) << test::describe(report);
}

TEST(Casino, WinsWhileWageringGoToTheBonusAndDeadBonusWinsAreForfeited)
{
  MemoryLedger m;
  activate(m, 100, 1000);
  ASSERT_EQ(placeBet(m, 10, "b1").result, PostingResult::Posted);
  ASSERT_EQ(placeWin(m, 0, 25, "w1").result, PostingResult::Posted);
  EXPECT_EQ(m.balance(locked()), 115);

  ASSERT_EQ(m.ledger.post(bonusEnd(test::meta(), {P, kEur, kBonus}, "expired")).result, PostingResult::Posted);
  EXPECT_EQ(m.balance(forfeited()), 115);
  EXPECT_EQ(m.ledger.post(bonusEnd(test::meta(), {P, kEur, kBonus}, "expired")).result, PostingResult::AlreadyPosted);

  ASSERT_EQ(placeWin(m, 0, 7, "w2", ClosedBonusRoute::Dead).result, PostingResult::Posted);
  EXPECT_EQ(m.balance(forfeited()), 122);
  EXPECT_EQ(m.available(P), 0);
}

TEST(Casino, RefundReversesTheBetIncludingItsWageringContribution)
{
  MemoryLedger m;
  activate(m, 100, 1000);
  auto out = placeBet(m, 40, "b1");
  ASSERT_EQ(out.result, PostingResult::Posted);
  EXPECT_EQ(m.balance(wagered()), 40);
  ASSERT_EQ(m.ledger.reverse(out.entryId, UpdateBalanceReason::CasinoRefund, "casino").result, PostingResult::Posted);
  EXPECT_EQ(m.balance(locked()), 100);
  EXPECT_EQ(m.balance(wagered()), 0);
  EXPECT_EQ(m.balance(clearing()), 0);
}

TEST(Casino, ResentCallbackPostsOnce)
{
  MemoryLedger m;
  activate(m, 100, 1000);
  ASSERT_EQ(placeBet(m, 40, "dup").result, PostingResult::Posted);
  EXPECT_EQ(placeBet(m, 40, "dup").result, PostingResult::AlreadyPosted);
  EXPECT_EQ(placeBet(m, 41, "dup").result, PostingResult::IdempotencyConflict);
  EXPECT_EQ(m.balance(locked()), 60);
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
        {
          placeBet(m, 5, "c" + std::to_string(t) + "-" + std::to_string(i));
        }
      });
  }
  for (auto& th : threads)
  {
    th.join();
  }
  // Exactly one completion: the bonus account is closed and the money is conserved.
  EXPECT_FALSE(m.account(locked())->open);
  EXPECT_EQ(m.balance(wagered()), 100);
  EXPECT_EQ(m.available(P) + m.balance(clearing()) + m.balance(forfeited()), 1000);
  auto report = m.reconcile();
  EXPECT_TRUE(report.clean()) << test::describe(report);
}
