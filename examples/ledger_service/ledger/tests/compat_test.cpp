// The operations account_service performs today, posted through the ledger (COMPATIBILITY.md):
// hand results as per-player nets, bonuses to a table, seating with the rejoin rule, partial
// cashouts, tournaments with a pool and chips, partial casino bets, zero wins, rollbacks, the casino
// bonus wallet v2, a withdrawal with a confirmed forfeiture, managed flushes, FX and openings.

#include "test_support.h"

#include <cmath>
#include <limits>
#include <vector>

#include <gtest/gtest.h>

using namespace ledger;
using namespace ledger::chart;
using namespace ledger::templates;
using ledger::test::kEur;
using ledger::test::kUsd;
using ledger::test::MemoryLedger;

namespace
{

const OwnerId alice = 1, bob = 2, carol = 3;
const Unit kChips{
  .moneyType = MoneyType::TournamentChips,
  .currency  = Currency::TournamentChip,
};

AccountKey inPlay(OwnerId p, const std::string& table = "t1", Unit u = kEur)
{
  return playerKey(AccountType::PlayerInPlay, p, u, table);
}

void expectPosted(const PostOutcome& out)
{
  ASSERT_EQ(out.result, PostingResult::Posted) << toStringStd(out.result) << ": " << out.message;
}

void seat(MemoryLedger& m, OwnerId p, Amount chips, const std::string& table = "t1")
{
  m.fund(p, chips);
  expectPosted(m.ledger.post(poker::boughtIn(test::meta(UpdateBalanceReason::BuyIn),
                                             p,
                                             table,
                                             Funds{
                                               .unit   = kEur,
                                               .amount = chips,
                                             },
                                             "buyin:" + table + ":" + std::to_string(p))));
}

bool isOpen(const MemoryLedger& m, const AccountKey& k)
{
  const auto a = m.account(k);
  return !a || a->open;
}

void expectClean(MemoryLedger& m)
{
  const auto report = m.reconcile();
  EXPECT_TRUE(report.violations.empty()) << test::describe(report);
}

} // namespace

// --- Poker ---------------------------------------------------------------------------------------

TEST(HandFromNets, LosersPayRakeToHouseAndChipsToWinners)
{
  MemoryLedger m;
  seat(m, alice, 100);
  seat(m, bob, 100);
  seat(m, carol, 100);
  const poker::NetSettlementArgs hand{
    .tableId = "t1",
    .handId  = "h1",
    .rake =
      Funds{
        .unit   = kEur,
        .amount = 3,
      },
    .players = {{
                  .player = alice,
                  .net =
                    Funds{
                      .unit   = kEur,
                      .amount = -50,
                    },
                  .participation = 1'875'000,
                },
                {
                  .player = bob,
                  .net =
                    Funds{
                      .unit   = kEur,
                      .amount = -30,
                    },
                  .participation = 1'125'000,
                },
                {
                  .player = carol,
                  .net =
                    Funds{
                      .unit   = kEur,
                      .amount = 77,
                    },
                }},
  };
  const auto spec = poker::handNetsSettled(test::meta(UpdateBalanceReason::ShowdownWinLoss), hand);
  ASSERT_TRUE(spec.ok()) << spec.error;
  expectPosted(m.ledger.post(*spec.value));
  EXPECT_EQ(m.balance(inPlay(alice)), 50);
  EXPECT_EQ(m.balance(inPlay(bob)), 70);
  EXPECT_EQ(m.balance(inPlay(carol)), 177);
  EXPECT_EQ(m.ledger.post(*spec.value).result, PostingResult::AlreadyPosted) << "one entry per hand";
  expectClean(m);
}

TEST(HandFromNets, FinalizationClosesTheTableAccountItEmpties)
{
  MemoryLedger m;
  seat(m, alice, 40);
  seat(m, bob, 100);
  const poker::NetSettlementArgs hand{
    .tableId = "t1",
    .handId  = "h2",
    .rake =
      Funds{
        .unit   = kEur,
        .amount = 2,
      },
    .players = {{
                  .player = alice,
                  .net =
                    Funds{
                      .unit   = kEur,
                      .amount = -40,
                    },
                  .participation = 1,
                  .leftTable     = true,
                },
                {
                  .player = bob,
                  .net =
                    Funds{
                      .unit   = kEur,
                      .amount = 38,
                    },
                  .participation = 1,
                  .leftTable     = true,
                }},
  };
  const auto spec = poker::handNetsSettled(test::meta(UpdateBalanceReason::ShowdownWinLossFinalization), hand);
  ASSERT_TRUE(spec.ok()) << spec.error;
  expectPosted(m.ledger.post(*spec.value));
  EXPECT_FALSE(isOpen(m, inPlay(alice))) << "emptied by the hand";
  EXPECT_TRUE(isOpen(m, inPlay(bob))) << "a winner who left keeps the chips until cashed out";
  EXPECT_EQ(m.balance(inPlay(bob)), 138);
}

TEST(HandFromNets, AShortStackWinnerNeverDipsBelowZero)
{
  MemoryLedger m;
  seat(m, alice, 1);
  seat(m, bob, 100);
  const poker::NetSettlementArgs hand{
    .tableId = "t1",
    .handId  = "h3",
    .rake =
      Funds{
        .unit   = kEur,
        .amount = 2,
      },
    .players = {{
                  .player = alice,
                  .net =
                    Funds{
                      .unit   = kEur,
                      .amount = 48,
                    },
                  .participation = 1,
                },
                {
                  .player = bob,
                  .net =
                    Funds{
                      .unit   = kEur,
                      .amount = -50,
                    },
                  .participation = 1,
                }},
  };
  const auto spec = poker::handNetsSettled(test::meta(UpdateBalanceReason::ShowdownWinLoss), hand);
  ASSERT_TRUE(spec.ok()) << spec.error;
  expectPosted(m.ledger.post(*spec.value));
  EXPECT_EQ(m.balance(inPlay(alice)), 49);
  expectClean(m);
}

TEST(HandFromNets, RefusesResultsThatDontBalance)
{
  const poker::NetSettlementArgs unbalanced{
    .tableId = "t1",
    .handId  = "h",
    .rake =
      Funds{
        .unit   = kEur,
        .amount = 0,
      },
    .players = {{
                  .player = alice,
                  .net =
                    Funds{
                      .unit   = kEur,
                      .amount = -10,
                    },
                },
                {
                  .player = bob,
                  .net =
                    Funds{
                      .unit   = kEur,
                      .amount = 9,
                    },
                }},
  };
  EXPECT_FALSE(poker::handNetsSettled(test::meta(UpdateBalanceReason::WinLoss), unbalanced).ok());
  const poker::NetSettlementArgs twice{
    .tableId = "t1",
    .handId  = "h",
    .rake =
      Funds{
        .unit   = kEur,
        .amount = 0,
      },
    .players = {{
                  .player = alice,
                  .net =
                    Funds{
                      .unit   = kEur,
                      .amount = -10,
                    },
                },
                {
                  .player = alice,
                  .net =
                    Funds{
                      .unit   = kEur,
                      .amount = 10,
                    },
                }},
  };
  EXPECT_FALSE(poker::handNetsSettled(test::meta(UpdateBalanceReason::WinLoss), twice).ok());
  const poker::NetSettlementArgs nobodyRaked{
    .tableId = "t1",
    .handId  = "h",
    .rake =
      Funds{
        .unit   = kEur,
        .amount = 1,
      },
    .players = {{
                  .player = alice,
                  .net =
                    Funds{
                      .unit   = kEur,
                      .amount = -10,
                    },
                },
                {
                  .player = bob,
                  .net =
                    Funds{
                      .unit   = kEur,
                      .amount = 9,
                    },
                }},
  };
  EXPECT_FALSE(poker::handNetsSettled(test::meta(UpdateBalanceReason::WinLoss), nobodyRaked).ok()) << "rake needs participation to attribute it";
}

TEST(HandFromNets, ParticipationRakeIsBookedExactlyAsPoints)
{
  // The game server's participation rake is a double: 1 cent of rake shared by three equal
  // contributors is 0.333… each. Points keep it exact: 1,000,000 points, largest remainder.
  MemoryLedger m;
  seat(m, alice, 100);
  seat(m, bob, 100);
  seat(m, carol, 100);
  const Amount third = std::llround(1.0 / 3.0 * static_cast<double>(chart::kRakePointsPerMinor));
  const poker::NetSettlementArgs hand{
    .tableId = "t1",
    .handId  = "hp",
    .rake =
      Funds{
        .unit   = kEur,
        .amount = 1,
      },
    .players = {{
                  .player = alice,
                  .net =
                    Funds{
                      .unit   = kEur,
                      .amount = -10,
                    },
                  .participation = third,
                },
                {
                  .player = bob,
                  .net =
                    Funds{
                      .unit   = kEur,
                      .amount = -10,
                    },
                  .participation = third,
                },
                {
                  .player = carol,
                  .net =
                    Funds{
                      .unit   = kEur,
                      .amount = 19,
                    },
                  .participation = third,
                }},
  };
  const auto spec = poker::handNetsSettled(test::meta(UpdateBalanceReason::ShowdownWinLoss), hand);
  ASSERT_TRUE(spec.ok()) << spec.error;
  expectPosted(m.ledger.post(*spec.value));
  const Unit points = *rakePointsUnit(kEur);
  EXPECT_EQ(m.balance(playerKey(AccountType::PlayerRakePoints, alice, points)), 333'334) << "the remainder goes to the earlier player";
  EXPECT_EQ(m.balance(playerKey(AccountType::PlayerRakePoints, bob, points)), 333'333);
  EXPECT_EQ(m.balance(playerKey(AccountType::PlayerRakePoints, carol, points)), 333'333);
  EXPECT_EQ(m.balance(inPlay(carol)), 119);
  expectClean(m);

  // Over many hands the points add up to exactly the rake: a bonus paid from them rounds once.
  EXPECT_EQ(poker::rakePoints(7, {{.participation = 1}, {.participation = 1}, {.participation = 1}}), (std::vector<Amount>{2'333'334, 2'333'333, 2'333'333}));
  EXPECT_EQ(poker::rakePoints(0, {{.participation = 5}}), (std::vector<Amount>{0}));
}

TEST(HandFromNets, ReconciliationCatchesRakeWithoutPoints)
{
  // I11: the points issued always equal house_rake x 10^6. A hand that books rake but no points
  // (here built by hand: the templates never do) is reported.
  MemoryLedger m;
  seat(m, alice, 100);
  auto s           = templates::makeSpec(JournalTemplate::PokerHandNetsSettled, test::meta(UpdateBalanceReason::ShowdownWinLoss));
  s.idempotencyKey = "hand:t1:raw";
  s.transfers.push_back(TransferSpec{inPlay(alice), houseKey(AccountType::HouseRake, kEur, "0"), 5, std::nullopt});
  expectPosted(m.ledger.post(s));
  const auto report = m.reconcile();
  ASSERT_EQ(report.violations.size(), 1u) << test::describe(report);
  const auto violation = test::itemAt(report.violations, 0);
  EXPECT_EQ(violation.invariant, "I11") << violation.message;
}

TEST(Seating, TheEntryPaysTheBuyInAndTheRestGoesBack)
{
  MemoryLedger m;
  m.fund(alice, 150);
  expectPosted(
    m.ledger.post(poker::waitlistReserved(test::meta(UpdateBalanceReason::WaitlistReserve), alice, "e1", Funds{.unit = kEur, .amount = 100}, "reserve:e1")));
  const poker::SeatArgs smaller{.player = alice, .funds = Funds{.unit = kEur, .amount = 80}, .entryId = "e1", .tableId = "t1", .idempotencyKey = "seat:e1"};
  expectPosted(m.ledger.post(poker::boughtIn(test::meta(UpdateBalanceReason::BuyIn), smaller)));
  EXPECT_EQ(m.balance(inPlay(alice)), 80);
  EXPECT_EQ(m.available(alice), 70);
  EXPECT_FALSE(isOpen(m, playerKey(AccountType::PlayerInWaitlist, alice, kEur, "e1")));

  expectPosted(
    m.ledger.post(poker::waitlistReserved(test::meta(UpdateBalanceReason::WaitlistReserve), alice, "e2", Funds{.unit = kEur, .amount = 50}, "reserve:e2")));
  const poker::SeatArgs larger{.player = alice, .funds = Funds{.unit = kEur, .amount = 60}, .entryId = "e2", .tableId = "t2", .idempotencyKey = "seat:e2"};
  expectPosted(m.ledger.post(poker::boughtIn(test::meta(UpdateBalanceReason::BuyIn), larger)));
  EXPECT_EQ(m.balance(inPlay(alice, "t2")), 60);
  EXPECT_EQ(m.available(alice), 10);
}

TEST(Cashout, PartOfTheStackAndThenTheRestClosesTheTable)
{
  MemoryLedger m;
  seat(m, alice, 100);
  expectPosted(m.ledger.post(poker::cashedOut(test::meta(UpdateBalanceReason::Cashout), alice, "t1", Funds{.unit = kEur, .amount = 30}, "cashout:1")));
  EXPECT_EQ(m.balance(inPlay(alice)), 70);
  EXPECT_TRUE(isOpen(m, inPlay(alice)));
  expectPosted(m.ledger.post(poker::cashedOut(test::meta(UpdateBalanceReason::Cashout), alice, "t1", Funds{.unit = kEur, .amount = 70}, "cashout:2")));
  EXPECT_FALSE(isOpen(m, inPlay(alice)));
  EXPECT_EQ(m.available(alice), 100);
}

TEST(TableBonuses, RakebackAndPromotionsCanGoToTheChips)
{
  MemoryLedger m;
  seat(m, alice, 100);
  expectPosted(
    m.ledger.post(poker::rakebackPaid(test::meta(UpdateBalanceReason::Rakeback), alice, Funds{.unit = kEur, .amount = 5}, "rakeback:h1:1", std::string("t1"))));
  expectPosted(m.ledger.post(promo::credited(
    test::meta(UpdateBalanceReason::KickStarterBonus), alice, "kickstarter", Funds{.unit = kEur, .amount = 7}, "kick:h1:1", std::string("t1"))));
  EXPECT_EQ(m.balance(inPlay(alice)), 112);
  EXPECT_EQ(m.available(alice), 0);
}

// --- Tournaments ---------------------------------------------------------------------------------

TEST(Tournament, PoolFeeAndChipsFromBuyInToClose)
{
  MemoryLedger m;
  m.fund(alice, 110);
  expectPosted(
    m.ledger.post(poker::waitlistReserved(test::meta(UpdateBalanceReason::WaitlistReserve), alice, "e1", Funds{.unit = kEur, .amount = 110}, "reserve:e1")));
  const tournament::BuyInArgs fromEntry{.player       = alice,
                                        .tournamentId = "T1",
                                        .entryId      = std::string("e1"),
                                        .buyIn        = Funds{.unit = kEur, .amount = 100},
                                        .fee          = Funds{.unit = kEur, .amount = 10},
                                        .session      = "tt1",
                                        .chips        = Funds{.unit = kChips, .amount = 1500}};
  expectPosted(m.ledger.post(tournament::boughtIn(test::meta(UpdateBalanceReason::BuyIn), fromEntry)));
  m.fund(bob, 110);
  const tournament::BuyInArgs fromAvailable{.player       = bob,
                                            .tournamentId = "T1",
                                            .buyIn        = Funds{.unit = kEur, .amount = 100},
                                            .fee          = Funds{.unit = kEur, .amount = 10},
                                            .session      = "tt1",
                                            .chips        = Funds{.unit = kChips, .amount = 1500}};
  expectPosted(m.ledger.post(tournament::boughtIn(test::meta(UpdateBalanceReason::BuyIn), fromAvailable)));
  const AccountKey pool = houseKey(AccountType::TournamentPool, kEur, "T1");
  EXPECT_EQ(m.balance(pool), 200);
  EXPECT_EQ(m.balance(houseKey(AccountType::HouseFeeIncome, kEur, "0")), 20);
  EXPECT_EQ(m.balance(inPlay(alice, "tt1", kChips)), 1500);
  EXPECT_FALSE(isOpen(m, playerKey(AccountType::PlayerInWaitlist, alice, kEur, "e1")));

  // A hand in chips: A busts and leaves.
  const poker::NetSettlementArgs hand{.tableId = "tt1",
                                      .handId  = "th1",
                                      .rake    = Funds{.unit = kChips, .amount = 0},
                                      .players = {{.player = alice, .net = Funds{.unit = kChips, .amount = -1500}, .leftTable = true},
                                                  {.player = bob, .net = Funds{.unit = kChips, .amount = 1500}}}};
  const auto spec = poker::handNetsSettled(test::meta(UpdateBalanceReason::ShowdownWinLoss), hand);
  ASSERT_TRUE(spec.ok()) << spec.error;
  expectPosted(m.ledger.post(*spec.value));
  EXPECT_FALSE(isOpen(m, inPlay(alice, "tt1", kChips)));

  // B wins: chips burned, a prize above the pool (the house covers the overlay), the tournament closes.
  expectPosted(m.ledger.post(tournament::cashedOut(test::meta(UpdateBalanceReason::TournamentCashout), bob, kChips, "T1", "tt1", "T1:burn:2")));
  const tournament::PrizeArgs first{.player = bob, .tournamentId = "T1", .place = "1", .funds = Funds{.unit = kEur, .amount = 250}};
  expectPosted(m.ledger.post(tournament::prizeAwarded(test::meta(UpdateBalanceReason::AwardTournamentPrizes), first)));
  EXPECT_EQ(m.available(bob), 250);
  EXPECT_EQ(m.balance(houseKey(AccountType::HouseOverlayExpense, kEur)), -50);
  // The prize emptied the pool: closing moves nothing, but closes the pool and the chip issuer.
  const auto closed = m.ledger.post(tournament::closed(test::meta(UpdateBalanceReason::AwardTournamentPrizes), kEur, kChips, "T1"));
  EXPECT_EQ(closed.result, PostingResult::NothingToPost) << closed.message;
  EXPECT_EQ(closed.closed.size(), 2u);
  EXPECT_EQ(m.ledger.post(tournament::closed(test::meta(UpdateBalanceReason::AwardTournamentPrizes), kEur, kChips, "T1")).result, PostingResult::NothingToPost)
    << "repeatable";
  EXPECT_FALSE(isOpen(m, pool));
  EXPECT_FALSE(isOpen(m, houseKey(AccountType::TournamentChipIssuer, kChips, "T1")));
  expectClean(m);
}

TEST(Tournament, RefundReturnsBuyInAndFeeAndBurnsTheChips)
{
  MemoryLedger m;
  m.fund(carol, 55);
  const tournament::BuyInArgs reg{.player       = carol,
                                  .tournamentId = "T2",
                                  .buyIn        = Funds{.unit = kEur, .amount = 50},
                                  .fee          = Funds{.unit = kEur, .amount = 5},
                                  .session      = "tt2",
                                  .chips        = Funds{.unit = kChips, .amount = 1000}};
  expectPosted(m.ledger.post(tournament::boughtIn(test::meta(UpdateBalanceReason::BuyIn), reg)));
  const tournament::RefundArgs back{.player       = carol,
                                    .tournamentId = "T2",
                                    .buyIn        = Funds{.unit = kEur, .amount = 50},
                                    .fee          = Funds{.unit = kEur, .amount = 5},
                                    .chipUnit     = kChips,
                                    .session      = "tt2"};
  expectPosted(m.ledger.post(tournament::refunded(test::meta(UpdateBalanceReason::TournamentLogicErrorRestore), back)));
  EXPECT_EQ(m.available(carol), 55);
  EXPECT_FALSE(isOpen(m, inPlay(carol, "tt2", kChips)));
  EXPECT_EQ(m.balance(houseKey(AccountType::TournamentChipIssuer, kChips, "T2")), 0);
  expectClean(m);
}

TEST(Tournament, ClosingRefusesChipsStillInPlay)
{
  MemoryLedger m;
  m.fund(carol, 10);
  const tournament::BuyInArgs reg{.player       = carol,
                                  .tournamentId = "T3",
                                  .buyIn        = Funds{.unit = kEur, .amount = 10},
                                  .fee          = Funds{.unit = kEur, .amount = 0},
                                  .session      = "tt3",
                                  .chips        = Funds{.unit = kChips, .amount = 100}};
  expectPosted(m.ledger.post(tournament::boughtIn(test::meta(UpdateBalanceReason::BuyIn), reg)));
  EXPECT_EQ(m.ledger.post(tournament::closed(test::meta(UpdateBalanceReason::AwardTournamentPrizes), kEur, kChips, "T3")).result,
            PostingResult::PreconditionFailed);
}

// --- Casino --------------------------------------------------------------------------------------

namespace
{
const std::string kAgg = "slotegrator";

AccountKey clearing()
{
  return houseKey(AccountType::CasinoAggregatorClearing, kEur, kAgg);
}

PostOutcome realBet(MemoryLedger& m, OwnerId p, const std::string& tx, Amount stake, bool partial = false)
{
  const casino::BetArgs bet{
    .player = p, .aggregator = kAgg, .roundId = "r-" + tx, .aggregatorTxId = tx, .stake = Funds{.unit = kEur, .amount = stake}, .partial = partial};
  return m.ledger.post(casino::betPlaced(test::meta(partial ? UpdateBalanceReason::CasinoWageringBet : UpdateBalanceReason::CasinoBet), bet));
}

PostOutcome realWin(MemoryLedger& m, OwnerId p, const std::string& tx, Amount amount)
{
  const casino::WinArgs win{.player = p, .aggregator = kAgg, .roundId = "r-" + tx, .aggregatorTxId = tx, .funds = Funds{.unit = kEur, .amount = amount}};
  return m.ledger.post(casino::winPaid(test::meta(UpdateBalanceReason::CasinoWin), win));
}

std::vector<casino::RolledBack> legsOfTx(MemoryLedger& m, const std::string& tx)
{
  const auto entries = m.entriesByLink(Link{.type = LinkType::AggregatorTx, .ref = tx});
  EXPECT_EQ(entries.size(), 1u);
  const auto entry = test::itemAt(entries, 0);
  if (!entry)
  {
    return {};
  }
  return casino::legsOf(*entry,
                        [&](AccountId id) noexcept -> std::optional<AccountKey>
                        {
                          const auto a = m.storage->account(id);
                          return a.ok() && a.value ? std::optional<AccountKey>(ledger::rows::key(*a.value)) : std::nullopt;
                        });
}
} // namespace

TEST(CasinoCompat, WageringBetTakesWhatTheRealWalletHolds)
{
  MemoryLedger m;
  m.fund(alice, 30);
  expectPosted(realBet(m, alice, "tx1", 100, true));
  EXPECT_EQ(m.available(alice), 0);
  EXPECT_EQ(m.balance(clearing()), 30);
  EXPECT_EQ(realBet(m, alice, "tx2", 100, true).result, PostingResult::PreconditionFailed) << "nothing left";
  EXPECT_EQ(realBet(m, alice, "tx3", 100).result, PostingResult::InsufficientFunds) << "a plain bet is all or nothing";
}

TEST(CasinoCompat, AZeroWinIsAcceptedAndPostsNothing)
{
  MemoryLedger m;
  EXPECT_EQ(realWin(m, alice, "tx0", 0).result, PostingResult::NothingToPost);
}

TEST(CasinoCompat, RollbackOfSpentWinningsLeavesADebt)
{
  MemoryLedger m;
  m.fund(alice, 100);
  expectPosted(realBet(m, alice, "b1", 100));
  expectPosted(realWin(m, alice, "w1", 500));
  expectPosted(m.ledger.post(p2p::transferred(test::meta(UpdateBalanceReason::TransferMoneyP2P), alice, bob, Funds{.unit = kEur, .amount = 450}, "p2p:1")));

  auto legs = legsOfTx(m, "b1");
  for (const auto& l : legsOfTx(m, "w1"))
  {
    legs.push_back(l);
  }
  const casino::RollbackArgs rb{
    .player = alice, .unit = kEur, .aggregator = kAgg, .roundId = "r1", .aggregatorTxId = "rb1", .targetTxIds = {"b1", "w1"}, .legs = legs};
  expectPosted(m.ledger.post(casino::rolledBack(test::meta(UpdateBalanceReason::CasinoRollback), rb)));
  // The win (500) goes back, the stake (100) comes back: -400 for a player holding 50.
  EXPECT_EQ(m.available(alice), 0);
  EXPECT_EQ(m.balance(playerKey(AccountType::PlayerDebt, alice, kEur)), -350);
  EXPECT_EQ(m.balance(clearing()), 0);
  expectClean(m);
}

// --- Casino bonus wallet v2 ----------------------------------------------------------------------

namespace
{
using namespace casino;

const Owner kOwner{.player = alice, .unit = kEur, .bonusId = "bonus-1"};

AccountKey principal()
{
  return playerKey(AccountType::PlayerBonusDeposit, alice, kEur, "bonus-1");
}

AccountKey held()
{
  return playerKey(AccountType::PlayerBonusWinnings, alice, kEur, "bonus-1");
}

AccountKey allowance()
{
  return playerKey(AccountType::BonusAllowance, alice, allowanceUnit(kEur), "bonus-1");
}

AccountKey forfeit()
{
  return houseKey(AccountType::HouseBonusForfeit, kEur);
}

void activateWithDeposit(MemoryLedger& m, Amount deposit, Amount cap)
{
  m.fund(alice, deposit);
  expectPosted(m.ledger.post(depositReserved(test::meta(UpdateBalanceReason::DepositApproveByPp), alice, "dep-1", Funds{.unit = kEur, .amount = deposit})));
  const ActivateArgs act{.owner = kOwner, .depositUuid = std::string("dep-1"), .cashoutCap = Funds{.unit = kOwner.unit, .amount = cap}};
  expectPosted(m.ledger.post(bonusActivated(test::meta(UpdateBalanceReason::CasinoBonusCompleted), act)));
}

PostOutcome walletWin(MemoryLedger& m, const std::string& tx, Amount amount)
{
  const WinArgs w{.player         = alice,
                  .aggregator     = kAgg,
                  .roundId        = "r-" + tx,
                  .aggregatorTxId = tx,
                  .funds          = Funds{.unit = kOwner.unit, .amount = amount},
                  .bonusId        = kOwner.bonusId};
  return m.ledger.post(casino::winPaid(test::meta(UpdateBalanceReason::CasinoWin), w));
}
} // namespace

TEST(Wallet, DepositReservationBecomesThePrincipal)
{
  MemoryLedger m;
  activateWithDeposit(m, 1000, 5000);
  EXPECT_EQ(m.available(alice), 0);
  EXPECT_EQ(m.balance(principal()), 1000);
  EXPECT_EQ(m.balance(allowance()), 5000);
  EXPECT_EQ(m.ledger.post(depositReleased(test::meta(UpdateBalanceReason::DepositApproveByPp), alice, kEur, "dep-1")).result, PostingResult::PreconditionFailed)
    << "a bonus took it";
}

TEST(Wallet, OneLiveBonusPerPlayerAndCurrency)
{
  MemoryLedger m;
  activateWithDeposit(m, 100, 500);
  const ActivateArgs secondEur{
    .owner      = Owner{.player = alice, .unit = kEur, .bonusId = "bonus-2"},
    .cashoutCap = Funds{.unit = kEur, .amount = 500},
  };
  EXPECT_EQ(m.ledger.post(bonusActivated(test::meta(UpdateBalanceReason::CasinoBonusCompleted), secondEur)).result, PostingResult::PreconditionFailed)
    << "the EUR slot is taken";
  const ActivateArgs firstUsd{
    .owner      = Owner{.player = alice, .unit = kUsd, .bonusId = "bonus-usd"},
    .cashoutCap = Funds{.unit = kUsd, .amount = 500},
  };
  expectPosted(m.ledger.post(bonusActivated(test::meta(UpdateBalanceReason::CasinoBonusCompleted), firstUsd)));
}

TEST(Wallet, StakesSpendPrincipalThenFreeMoneyThenHeldWinnings)
{
  MemoryLedger m;
  activateWithDeposit(m, 1000, 5000);
  m.fund(alice, 500);
  expectPosted(walletWin(m, "w1", 300));
  EXPECT_EQ(m.balance(held()), 300);
  const BetArgs bet{.player         = alice,
                    .aggregator     = kAgg,
                    .roundId        = "r",
                    .aggregatorTxId = "s1",
                    .stake          = Funds{.unit = kOwner.unit, .amount = 1700},
                    .bonusId        = kOwner.bonusId};
  expectPosted(m.ledger.post(betPlaced(test::meta(UpdateBalanceReason::CasinoBet), bet)));
  EXPECT_EQ(m.balance(principal()), 0);
  EXPECT_EQ(m.available(alice), 0);
  EXPECT_EQ(m.balance(held()), 100);

  const BetArgs wagering{.player         = alice,
                         .aggregator     = kAgg,
                         .roundId        = "r",
                         .aggregatorTxId = "s2",
                         .stake          = Funds{.unit = kOwner.unit, .amount = 1000},
                         .bonusId        = kOwner.bonusId,
                         .partial        = true};
  expectPosted(m.ledger.post(betPlaced(test::meta(UpdateBalanceReason::CasinoWageringBet), wagering)));
  EXPECT_EQ(m.balance(held()), 0) << "the casino covers the rest from the bonus balance";

  // Rolling the first stake back while the bonus is live puts every part back where it was.
  const casino::RollbackArgs rb{.player         = alice,
                                .unit           = kEur,
                                .aggregator     = kAgg,
                                .roundId        = "r",
                                .aggregatorTxId = "rb",
                                .bonusId        = std::string("bonus-1"),
                                .targetTxIds    = {"s1"},
                                .legs           = legsOfTx(m, "s1")};
  expectPosted(m.ledger.post(casino::rolledBack(test::meta(UpdateBalanceReason::CasinoRefund), rb)));
  EXPECT_EQ(m.balance(principal()), 1000);
  EXPECT_EQ(m.available(alice), 500);
  EXPECT_EQ(m.balance(held()), 200);
  expectClean(m);
}

TEST(Wallet, CompletionReleasesWithinTheCapAndUnlocksThePrincipal)
{
  // The policy's worked example: D 1000, held 2500, bonus 4000, cap 5000 → 2500 + 2500 released,
  // 1500 of bonus money forfeited (it is the casino's), 6000 available.
  MemoryLedger m;
  activateWithDeposit(m, 1000, 5000);
  expectPosted(walletWin(m, "w1", 2500));
  const SettleArgs done{
    .owner      = kOwner,
    .campaign   = "welcome",
    .externalId = "bonus-1",
    .bonusBalance =
      Funds{
        .unit   = kOwner.unit,
        .amount = 4000,
      },
  };
  expectPosted(m.ledger.post(bonusSettled(test::meta(UpdateBalanceReason::CasinoBonusCompleted), done)));
  EXPECT_EQ(m.available(alice), 6000);
  EXPECT_EQ(m.balance(houseKey(AccountType::HouseBonusExpense, kEur, "welcome")), -2500);
  EXPECT_EQ(m.balance(allowance()), 0);
  EXPECT_FALSE(isOpen(m, held()));
  EXPECT_FALSE(isOpen(m, principal()));

  // A late win after completion: nothing left of the allowance, so it is forfeited.
  expectPosted(walletWin(m, "w2", 100));
  EXPECT_EQ(m.balance(forfeit()), 100);
  // A late settle pays nothing either.
  const SettleArgs late{
    .owner      = kOwner,
    .campaign   = "welcome",
    .externalId = "late-1",
    .bonusBalance =
      Funds{
        .unit   = kOwner.unit,
        .amount = 50,
      },
  };
  EXPECT_EQ(m.ledger.post(bonusSettled(test::meta(UpdateBalanceReason::CasinoBonusCompleted), late)).result, PostingResult::NothingToPost);
  expectClean(m);
}

TEST(Wallet, CancellationForfeitsHeldWinningsAndFreesTheSlot)
{
  MemoryLedger m;
  activateWithDeposit(m, 1000, 5000);
  expectPosted(walletWin(m, "w1", 300));
  const SettleArgs cancel{
    .owner      = kOwner,
    .campaign   = "welcome",
    .externalId = "wallet-cancel",
    .bonusBalance =
      Funds{
        .unit   = kOwner.unit,
        .amount = 0,
      },
    .completed = false,
  };
  expectPosted(m.ledger.post(bonusSettled(test::meta(UpdateBalanceReason::CasinoBonusForfeiture), cancel)));
  EXPECT_EQ(m.available(alice), 1000);
  EXPECT_EQ(m.balance(forfeit()), 300);
  EXPECT_FALSE(isOpen(m, allowance()));

  // A win after the cancel is forfeited; rolling it back takes it from the forfeit.
  expectPosted(walletWin(m, "w2", 40));
  const casino::RollbackArgs rb{
    .player         = alice,
    .unit           = kEur,
    .aggregator     = kAgg,
    .roundId        = "r",
    .aggregatorTxId = "rb",
    .bonusId        = std::string("bonus-1"),
    .targetTxIds    = {"w2"},
    .legs           = legsOfTx(m, "w2"),
  };
  expectPosted(m.ledger.post(casino::rolledBack(test::meta(UpdateBalanceReason::CasinoRollback), rb)));
  EXPECT_EQ(m.balance(forfeit()), 300);
  EXPECT_EQ(m.available(alice), 1000);

  const ActivateArgs next{
    .owner =
      Owner{
        .player  = alice,
        .unit    = kEur,
        .bonusId = "bonus-2",
      },
  };
  expectPosted(m.ledger.post(bonusActivated(test::meta(UpdateBalanceReason::CasinoBonusCompleted), next)));
  expectClean(m);
}

TEST(Wallet, PokerWinningsAreHeldWhileTheBonusIsLive)
{
  MemoryLedger m;
  activateWithDeposit(m, 100, 500);
  m.fund(alice, 70);
  expectPosted(m.ledger.post(bonusWinHeld(test::meta(UpdateBalanceReason::ShowdownWinLoss),
                                          kOwner,
                                          Funds{
                                            .unit   = kOwner.unit,
                                            .amount = 70,
                                          },
                                          "poker/t1/h1/24")));
  EXPECT_EQ(m.balance(held()), 70);
  EXPECT_EQ(m.available(alice), 0);
}

// --- Payments, managed players, FX, openings -----------------------------------------------------

TEST(PaymentsCompat, WithdrawalWithAConfirmedForfeiture)
{
  MemoryLedger m;
  m.fund(alice, 100);
  const withdrawal::Args w{
    .player = alice,
    .funds =
      Funds{
        .unit   = kEur,
        .amount = 60,
      },
    .provider        = "Skrill",
    .transactionUuid = "wd-1",
    .bonusForfeiture =
      Funds{
        .unit   = kEur,
        .amount = 10,
      },
  };
  expectPosted(m.ledger.post(withdrawal::requested(test::meta(UpdateBalanceReason::WithdrawalRequestByPlayer), w)));
  EXPECT_EQ(m.available(alice), 30);
  EXPECT_EQ(m.balance(playerKey(AccountType::PlayerPendingWithdrawal, alice, kEur)), 60);
  EXPECT_EQ(m.balance(houseKey(AccountType::HouseBonusForfeit, kEur)), 10);
}

TEST(ManagedCompat, FlushTakesEverythingUnderTheLock)
{
  MemoryLedger m;
  expectPosted(m.ledger.post(managed::toppedUp(test::meta(UpdateBalanceReason::ManagedPlayerTopUp),
                                               alice,
                                               Funds{
                                                 .unit   = kEur,
                                                 .amount = 70,
                                               },
                                               "top-up:1")));
  expectPosted(m.ledger.post(managed::flushed(test::meta(UpdateBalanceReason::ManagedPlayerFlushBalance), alice, kEur, "flush:1")));
  EXPECT_EQ(m.available(alice), 0);
  EXPECT_EQ(m.ledger.post(managed::flushed(test::meta(UpdateBalanceReason::ManagedPlayerFlushBalance), alice, kEur, "flush:2")).result,
            PostingResult::NothingToPost);
}

TEST(FxCompat, ConversionBooksBothHalves)
{
  MemoryLedger m;
  m.fund(alice, 100);
  const currency::ConvertArgs c{
    .player = alice,
    .from =
      Funds{
        .unit   = kEur,
        .amount = 100,
      },
    .to =
      Funds{
        .unit   = kUsd,
        .amount = 110,
      },
    .idempotencyKey = "fx:1",
  };
  expectPosted(m.ledger.post(currency::converted(test::meta(UpdateBalanceReason::DepositApproveByPp), c)));
  EXPECT_EQ(m.available(alice, kEur), 0);
  EXPECT_EQ(m.available(alice, kUsd), 110);
  expectClean(m);
}

TEST(OpeningsCompat, AStartingGrantAndAPresavedBalanceOnTheSameAccount)
{
  MemoryLedger m;
  const AccountKey play = playerKey(AccountType::PlayerAvailable, alice, test::kPlay);
  expectPosted(m.ledger.post(balance::opened(test::meta(UpdateBalanceReason::Initial),
                                             play,
                                             Funds{
                                               .unit   = play.unit,
                                               .amount = 1000,
                                             },
                                             "initial:1")));
  expectPosted(m.ledger.post(balance::opened(test::meta(UpdateBalanceReason::PresavedBalance),
                                             play,
                                             Funds{
                                               .unit   = play.unit,
                                               .amount = 250,
                                             },
                                             "presaved:1")));
  EXPECT_EQ(m.balance(play), 1250);
}

// --- Withdrawal revision (HANDOVER D-R4) ---------------------------------------------------------

TEST(WithdrawalRevision, IsTheLatestWithdrawalRequestEntry)
{
  MemoryLedger m;
  m.fund(alice, 1000);
  EXPECT_EQ(m.latestEntryOf(alice, AccountType::PlayerPendingWithdrawal, JournalTemplate::WithdrawalRequested), std::nullopt);
  const withdrawal::Args first{
    .player = alice,
    .funds =
      Funds{
        .unit   = kEur,
        .amount = 100,
      },
    .provider        = "Skrill",
    .transactionUuid = "w1",
  };
  const auto one = m.ledger.post(withdrawal::requested(test::meta(UpdateBalanceReason::WithdrawalRequestByPlayer), first));
  expectPosted(one);
  EXPECT_EQ(m.latestEntryOf(alice, AccountType::PlayerPendingWithdrawal, JournalTemplate::WithdrawalRequested), one.entryId);
  const withdrawal::Args second{
    .player = alice,
    .funds =
      Funds{
        .unit   = kEur,
        .amount = 50,
      },
    .provider        = "Skrill",
    .transactionUuid = "w2",
  };
  const auto two = m.ledger.post(withdrawal::requested(test::meta(UpdateBalanceReason::WithdrawalRequestByPlayer), second));
  expectPosted(two);
  EXPECT_EQ(m.latestEntryOf(alice, AccountType::PlayerPendingWithdrawal, JournalTemplate::WithdrawalRequested), two.entryId);
  EXPECT_EQ(m.latestEntryOf(bob, AccountType::PlayerPendingWithdrawal, JournalTemplate::WithdrawalRequested), std::nullopt);
}

// --- Overflow ------------------------------------------------------------------------------------
// The API takes any int64 an amount's type allows, so a template that adds, negates or scales them
// refuses the request (Invalid) instead of wrapping around.

TEST(Overflow, ExtremeAmountsAreRefusedNotWrapped)
{
  constexpr Amount kMin = std::numeric_limits<Amount>::min();
  constexpr Amount kMax = std::numeric_limits<Amount>::max();
  const auto eur        = [](const Amount amount)
  {
    return Funds{
      .unit   = kEur,
      .amount = amount,
    };
  };
  MemoryLedger m;

  EXPECT_EQ(m.ledger.post(balance::adjusted(test::staff(), alice, eur(kMin), "adj-min")).result, PostingResult::Invalid) << "-INT64_MIN has no value";

  const withdrawal::Args paid{
    .player          = alice,
    .funds           = eur(100),
    .provider        = "Skrill",
    .transactionUuid = "wd-max",
    .feeToHouse      = eur(kMax),
    .tax             = eur(kMax),
    .taxCountry      = "BR",
  };
  EXPECT_EQ(m.ledger.post(withdrawal::paid(test::meta(), paid)).result, PostingResult::Invalid) << "fee + tax would overflow";

  const poker::NetSettlementArgs nets{
    .tableId = "t9",
    .handId  = "h9",
    .rake    = eur(0),
    .players =
      {
        {.player = alice, .net = eur(kMax), .participation = 1},
        {.player = bob, .net = eur(kMax), .participation = 1},
        {.player = carol, .net = eur(kMin), .participation = 1},
      },
  };
  EXPECT_EQ(m.ledger.post(poker::handNetsSettled(test::meta(), nets)).result, PostingResult::Invalid) << "the nets' sum overflows";

  const Amount rake = kMax / 1'000'000 + 1;
  const poker::NetSettlementArgs raked{
    .tableId = "t9",
    .handId  = "h10",
    .rake    = eur(rake),
    .players =
      {
        {.player = alice, .net = eur(-rake), .participation = 1},
        {.player = bob, .net = eur(0), .participation = 1},
      },
  };
  EXPECT_EQ(m.ledger.post(poker::handNetsSettled(test::meta(), raked)).result, PostingResult::Invalid) << "rake x 10^6 overflows";
  expectClean(m);
}
