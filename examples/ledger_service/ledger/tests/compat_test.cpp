// The operations account_service performs today, posted through the ledger (COMPATIBILITY.md):
// hand results as per-player nets, bonuses to a table, seating with the rejoin rule, partial
// cashouts, tournaments with a pool and chips, partial casino bets, zero wins, rollbacks, the casino
// bonus wallet v2, a withdrawal with a confirmed forfeiture, managed flushes, FX and openings.

#include "test_support.h"

#include <gtest/gtest.h>

#include <cmath>
#include <vector>

using namespace ledger;
using namespace ledger::chart;
using namespace ledger::templates;
using ledger::test::kEur;
using ledger::test::kUsd;
using ledger::test::MemoryLedger;

namespace
{

const OwnerId A = 1, B = 2, C = 3, D = 4;
const Unit kChips{ 4, 978 };

AccountKey inPlay(OwnerId p, const std::string& table = "t1", Unit u = kEur)
{
  return playerKey(acct::PlayerInPlay, p, u, table);
}

void expectPosted(const PostOutcome& out)
{
  ASSERT_EQ(out.result, PostResult::Posted) << toString(out.result) << ": " << out.message;
}

void seat(MemoryLedger& m, OwnerId p, Amount chips, const std::string& table = "t1")
{
  m.fund(p, chips);
  expectPosted(m.ledger.post(poker::buyIn(test::meta(12), p, kEur, table, chips, "buyin:" + table + ":" + std::to_string(p))));
}

bool isOpen(const MemoryLedger& m, const AccountKey& k)
{
  const auto a = m.ledger.account(k);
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
  seat(m, A, 100);
  seat(m, B, 100);
  seat(m, C, 100);
  const poker::NetSettlementArgs hand{ .tableId = "t1",
                                       .handId  = "h1",
                                       .unit    = kEur,
                                       .rake    = 3,
                                       .players = { { .player = A, .net = -50, .participation = 1'875'000 },
                                                    { .player = B, .net = -30, .participation = 1'125'000 },
                                                    { .player = C, .net = 77 } } };
  const auto spec = poker::settleHandFromNets(test::meta(24), hand);
  ASSERT_TRUE(spec.ok()) << spec.error;
  expectPosted(m.ledger.post(*spec.value));
  EXPECT_EQ(m.ledger.balanceOf(inPlay(A)), 50);
  EXPECT_EQ(m.ledger.balanceOf(inPlay(B)), 70);
  EXPECT_EQ(m.ledger.balanceOf(inPlay(C)), 177);
  EXPECT_EQ(m.ledger.post(*spec.value).result, PostResult::AlreadyPosted) << "one entry per hand";
  expectClean(m);
}

TEST(HandFromNets, FinalizationClosesTheTableAccountItEmpties)
{
  MemoryLedger m;
  seat(m, A, 40);
  seat(m, B, 100);
  const poker::NetSettlementArgs hand{ .tableId = "t1",
                                       .handId  = "h2",
                                       .unit    = kEur,
                                       .rake    = 2,
                                       .players = { { .player = A, .net = -40, .participation = 1, .leftTable = true },
                                                    { .player = B, .net = 38, .participation = 1, .leftTable = true } } };
  const auto spec = poker::settleHandFromNets(test::meta(25), hand);
  ASSERT_TRUE(spec.ok()) << spec.error;
  expectPosted(m.ledger.post(*spec.value));
  EXPECT_FALSE(isOpen(m, inPlay(A))) << "emptied by the hand";
  EXPECT_TRUE(isOpen(m, inPlay(B))) << "a winner who left keeps the chips until cashed out";
  EXPECT_EQ(m.ledger.balanceOf(inPlay(B)), 138);
}

TEST(HandFromNets, AShortStackWinnerNeverDipsBelowZero)
{
  MemoryLedger m;
  seat(m, A, 1);
  seat(m, B, 100);
  const poker::NetSettlementArgs hand{ .tableId = "t1",
                                       .handId  = "h3",
                                       .unit    = kEur,
                                       .rake    = 2,
                                       .players = { { .player = A, .net = 48, .participation = 1 }, { .player = B, .net = -50, .participation = 1 } } };
  const auto spec = poker::settleHandFromNets(test::meta(24), hand);
  ASSERT_TRUE(spec.ok()) << spec.error;
  expectPosted(m.ledger.post(*spec.value));
  EXPECT_EQ(m.ledger.balanceOf(inPlay(A)), 49);
  expectClean(m);
}

TEST(HandFromNets, RefusesResultsThatDontBalance)
{
  const poker::NetSettlementArgs unbalanced{ .tableId = "t1", .handId = "h", .unit = kEur, .players = { { .player = A, .net = -10 }, { .player = B, .net = 9 } } };
  EXPECT_FALSE(poker::settleHandFromNets(test::meta(16), unbalanced).ok());
  const poker::NetSettlementArgs twice{ .tableId = "t1", .handId = "h", .unit = kEur, .players = { { .player = A, .net = -10 }, { .player = A, .net = 10 } } };
  EXPECT_FALSE(poker::settleHandFromNets(test::meta(16), twice).ok());
  const poker::NetSettlementArgs nobodyRaked{ .tableId = "t1",
                                              .handId  = "h",
                                              .unit    = kEur,
                                              .rake    = 1,
                                              .players = { { .player = A, .net = -10 }, { .player = B, .net = 9 } } };
  EXPECT_FALSE(poker::settleHandFromNets(test::meta(16), nobodyRaked).ok()) << "rake needs participation to attribute it";
}

TEST(HandFromNets, ParticipationRakeIsBookedExactlyAsPoints)
{
  // The game server's participation rake is a double: 1 cent of rake shared by three equal
  // contributors is 0.333… each. Points keep it exact: 1,000,000 points, largest remainder.
  MemoryLedger m;
  seat(m, A, 100);
  seat(m, B, 100);
  seat(m, C, 100);
  const Amount third = std::llround(1.0 / 3.0 * static_cast<double>(chart::kRakePointsPerMinor));
  const poker::NetSettlementArgs hand{ .tableId = "t1",
                                       .handId  = "hp",
                                       .unit    = kEur,
                                       .rake    = 1,
                                       .players = { { .player = A, .net = -10, .participation = third },
                                                    { .player = B, .net = -10, .participation = third },
                                                    { .player = C, .net = 19, .participation = third } } };
  const auto spec = poker::settleHandFromNets(test::meta(24), hand);
  ASSERT_TRUE(spec.ok()) << spec.error;
  expectPosted(m.ledger.post(*spec.value));
  const Unit points = rakePointsUnit(kEur);
  EXPECT_EQ(m.ledger.balanceOf(playerKey(acct::PlayerRakePoints, A, points)), 333'334) << "the remainder goes to the earlier player";
  EXPECT_EQ(m.ledger.balanceOf(playerKey(acct::PlayerRakePoints, B, points)), 333'333);
  EXPECT_EQ(m.ledger.balanceOf(playerKey(acct::PlayerRakePoints, C, points)), 333'333);
  EXPECT_EQ(m.ledger.balanceOf(inPlay(C)), 119);
  expectClean(m);

  // Over many hands the points add up to exactly the rake: a bonus paid from them rounds once.
  EXPECT_EQ(poker::rakePoints(7, { { .participation = 1 }, { .participation = 1 }, { .participation = 1 } }),
            (std::vector<Amount>{ 2'333'334, 2'333'333, 2'333'333 }));
  EXPECT_EQ(poker::rakePoints(0, { { .participation = 5 } }), (std::vector<Amount>{ 0 }));
}

TEST(HandFromNets, ReconciliationCatchesRakeWithoutPoints)
{
  // I11: the points issued always equal house_rake x 10^6. A hand that books rake but no points
  // (here built by hand: the templates never do) is reported.
  MemoryLedger m;
  seat(m, A, 100);
  auto s           = templates::makeSpec(tpl::HandSettlementNet, test::meta(24));
  s.idempotencyKey = "hand:t1:raw";
  s.transfers.push_back(TransferSpec{ inPlay(A), houseKey(acct::HouseRake, kEur, "0"), 5, std::nullopt });
  expectPosted(m.ledger.post(s));
  const auto report = m.reconcile();
  ASSERT_EQ(report.violations.size(), 1u) << test::describe(report);
  EXPECT_EQ(report.violations[0].invariant, "I11") << report.violations[0].message;
}

TEST(Seating, TheEntryPaysTheBuyInAndTheRestGoesBack)
{
  MemoryLedger m;
  m.fund(A, 150);
  expectPosted(m.ledger.post(poker::waitlistReserve(test::meta(10), A, kEur, "e1", 100, "reserve:e1")));
  const poker::SeatArgs smaller{ .player = A, .unit = kEur, .entryId = "e1", .tableId = "t1", .amount = 80, .idempotencyKey = "seat:e1" };
  expectPosted(m.ledger.post(poker::seatFromWaitlist(test::meta(12), smaller)));
  EXPECT_EQ(m.ledger.balanceOf(inPlay(A)), 80);
  EXPECT_EQ(m.available(A), 70);
  EXPECT_FALSE(isOpen(m, playerKey(acct::PlayerInWaitlist, A, kEur, "e1")));

  expectPosted(m.ledger.post(poker::waitlistReserve(test::meta(10), A, kEur, "e2", 50, "reserve:e2")));
  const poker::SeatArgs larger{ .player = A, .unit = kEur, .entryId = "e2", .tableId = "t2", .amount = 60, .idempotencyKey = "seat:e2" };
  expectPosted(m.ledger.post(poker::seatFromWaitlist(test::meta(12), larger)));
  EXPECT_EQ(m.ledger.balanceOf(inPlay(A, "t2")), 60);
  EXPECT_EQ(m.available(A), 10);
}

TEST(Cashout, PartOfTheStackAndThenTheRestClosesTheTable)
{
  MemoryLedger m;
  seat(m, A, 100);
  expectPosted(m.ledger.post(poker::cashoutAmount(test::meta(15), A, kEur, "t1", 30, "cashout:1")));
  EXPECT_EQ(m.ledger.balanceOf(inPlay(A)), 70);
  EXPECT_TRUE(isOpen(m, inPlay(A)));
  expectPosted(m.ledger.post(poker::cashoutAmount(test::meta(15), A, kEur, "t1", 70, "cashout:2")));
  EXPECT_FALSE(isOpen(m, inPlay(A)));
  EXPECT_EQ(m.available(A), 100);
}

TEST(TableBonuses, RakebackAndPromotionsCanGoToTheChips)
{
  MemoryLedger m;
  seat(m, A, 100);
  expectPosted(m.ledger.post(poker::rakeback(test::meta(18), A, kEur, 5, "rakeback:h1:1", std::string("t1"))));
  expectPosted(m.ledger.post(promo::credit(test::meta(67), A, kEur, "kickstarter", 7, "kick:h1:1", std::string("t1"))));
  EXPECT_EQ(m.ledger.balanceOf(inPlay(A)), 112);
  EXPECT_EQ(m.available(A), 0);
}

// --- Tournaments ---------------------------------------------------------------------------------

TEST(Tournament, PoolFeeAndChipsFromBuyInToClose)
{
  MemoryLedger m;
  m.fund(A, 110);
  expectPosted(m.ledger.post(poker::waitlistReserve(test::meta(10), A, kEur, "e1", 110, "reserve:e1")));
  const tournaments::BuyInArgs fromEntry{ .player       = A,
                                          .unit         = kEur,
                                          .tournamentId = "T1",
                                          .entryId      = std::string("e1"),
                                          .buyIn        = 100,
                                          .fee          = 10,
                                          .chipUnit     = kChips,
                                          .session      = "tt1",
                                          .chips        = 1500 };
  expectPosted(m.ledger.post(tournaments::buyIn(test::meta(12), fromEntry)));
  m.fund(B, 110);
  const tournaments::BuyInArgs fromAvailable{ .player       = B,
                                              .unit         = kEur,
                                              .tournamentId = "T1",
                                              .buyIn        = 100,
                                              .fee          = 10,
                                              .chipUnit     = kChips,
                                              .session      = "tt1",
                                              .chips        = 1500 };
  expectPosted(m.ledger.post(tournaments::buyIn(test::meta(12), fromAvailable)));
  const AccountKey pool = houseKey(acct::TournamentPool, kEur, "T1");
  EXPECT_EQ(m.ledger.balanceOf(pool), 200);
  EXPECT_EQ(m.ledger.balanceOf(houseKey(acct::HouseFeeIncome, kEur, "0")), 20);
  EXPECT_EQ(m.ledger.balanceOf(inPlay(A, "tt1", kChips)), 1500);
  EXPECT_FALSE(isOpen(m, playerKey(acct::PlayerInWaitlist, A, kEur, "e1")));

  // A hand in chips: A busts and leaves.
  const poker::NetSettlementArgs hand{ .tableId = "tt1",
                                       .handId  = "th1",
                                       .unit    = kChips,
                                       .players = { { .player = A, .net = -1500, .leftTable = true }, { .player = B, .net = 1500 } } };
  const auto spec = poker::settleHandFromNets(test::meta(24), hand);
  ASSERT_TRUE(spec.ok()) << spec.error;
  expectPosted(m.ledger.post(*spec.value));
  EXPECT_FALSE(isOpen(m, inPlay(A, "tt1", kChips)));

  // B wins: chips burned, a prize above the pool (the house covers the overlay), the tournament closes.
  expectPosted(m.ledger.post(tournaments::burnChips(test::meta(20), B, kChips, "T1", "tt1", "T1:burn:2")));
  const tournaments::PrizeArgs first{ .player = B, .unit = kEur, .tournamentId = "T1", .place = "1", .amount = 250 };
  expectPosted(m.ledger.post(tournaments::prize(test::meta(28), first)));
  EXPECT_EQ(m.available(B), 250);
  EXPECT_EQ(m.ledger.balanceOf(houseKey(acct::HouseOverlayExpense, kEur)), -50);
  // The prize emptied the pool: closing moves nothing, but closes the pool and the chip issuer.
  const auto closed = m.ledger.post(tournaments::close(test::meta(28), kEur, kChips, "T1"));
  EXPECT_EQ(closed.result, PostResult::NothingToPost) << closed.message;
  EXPECT_EQ(closed.closed.size(), 2u);
  EXPECT_EQ(m.ledger.post(tournaments::close(test::meta(28), kEur, kChips, "T1")).result, PostResult::NothingToPost) << "repeatable";
  EXPECT_FALSE(isOpen(m, pool));
  EXPECT_FALSE(isOpen(m, houseKey(acct::TournamentChipIssuer, kChips, "T1")));
  expectClean(m);
}

TEST(Tournament, RefundReturnsBuyInAndFeeAndBurnsTheChips)
{
  MemoryLedger m;
  m.fund(C, 55);
  const tournaments::BuyInArgs reg{ .player = C, .unit = kEur, .tournamentId = "T2", .buyIn = 50, .fee = 5, .chipUnit = kChips, .session = "tt2", .chips = 1000 };
  expectPosted(m.ledger.post(tournaments::buyIn(test::meta(12), reg)));
  const tournaments::RefundArgs back{ .player = C, .unit = kEur, .tournamentId = "T2", .buyIn = 50, .fee = 5, .chipUnit = kChips, .session = "tt2" };
  expectPosted(m.ledger.post(tournaments::refund(test::meta(22), back)));
  EXPECT_EQ(m.available(C), 55);
  EXPECT_FALSE(isOpen(m, inPlay(C, "tt2", kChips)));
  EXPECT_EQ(m.ledger.balanceOf(houseKey(acct::TournamentChipIssuer, kChips, "T2")), 0);
  expectClean(m);
}

TEST(Tournament, ClosingRefusesChipsStillInPlay)
{
  MemoryLedger m;
  m.fund(C, 10);
  const tournaments::BuyInArgs reg{ .player = C, .unit = kEur, .tournamentId = "T3", .buyIn = 10, .chipUnit = kChips, .session = "tt3", .chips = 100 };
  expectPosted(m.ledger.post(tournaments::buyIn(test::meta(12), reg)));
  EXPECT_EQ(m.ledger.post(tournaments::close(test::meta(28), kEur, kChips, "T3")).result, PostResult::PreconditionFailed);
}

// --- Casino --------------------------------------------------------------------------------------

namespace
{
const std::string kAgg = "slotegrator";

AccountKey clearing()
{
  return houseKey(acct::CasinoAggregatorClearing, kEur, kAgg);
}

PostOutcome realBet(MemoryLedger& m, OwnerId p, const std::string& tx, Amount stake, bool partial = false)
{
  const casino::BetArgs bet{ .player = p, .unit = kEur, .aggregator = kAgg, .roundId = "r-" + tx, .aggregatorTxId = tx, .stake = stake, .partial = partial };
  return m.ledger.post(casino::bet(test::meta(partial ? 94 : 74), bet));
}

PostOutcome realWin(MemoryLedger& m, OwnerId p, const std::string& tx, Amount amount)
{
  const casino::WinArgs win{ .player = p, .unit = kEur, .aggregator = kAgg, .roundId = "r-" + tx, .aggregatorTxId = tx, .realAmount = amount };
  return m.ledger.post(casino::win(test::meta(75), win));
}

std::vector<casino::RolledBack> legsOfTx(MemoryLedger& m, const std::string& tx)
{
  const auto ids = m.storage->entriesByLink(Link{ link::AggregatorTx, tx });
  EXPECT_EQ(ids.size(), 1u);
  const auto entry = m.ledger.entry(ids.at(0));
  return casino::legsOf(*entry,
                        [&](AccountId id) -> std::optional<AccountKey>
                        {
                          const auto a = m.storage->account(id);
                          return a ? std::optional<AccountKey>(a->key) : std::nullopt;
                        });
}
} // namespace

TEST(CasinoCompat, WageringBetTakesWhatTheRealWalletHolds)
{
  MemoryLedger m;
  m.fund(A, 30);
  expectPosted(realBet(m, A, "tx1", 100, true));
  EXPECT_EQ(m.available(A), 0);
  EXPECT_EQ(m.ledger.balanceOf(clearing()), 30);
  EXPECT_EQ(realBet(m, A, "tx2", 100, true).result, PostResult::PreconditionFailed) << "nothing left";
  EXPECT_EQ(realBet(m, A, "tx3", 100).result, PostResult::InsufficientFunds) << "a plain bet is all or nothing";
}

TEST(CasinoCompat, AZeroWinIsAcceptedAndPostsNothing)
{
  MemoryLedger m;
  EXPECT_EQ(realWin(m, A, "tx0", 0).result, PostResult::NothingToPost);
}

TEST(CasinoCompat, RollbackOfSpentWinningsLeavesADebt)
{
  MemoryLedger m;
  m.fund(A, 100);
  expectPosted(realBet(m, A, "b1", 100));
  expectPosted(realWin(m, A, "w1", 500));
  expectPosted(m.ledger.post(promo::p2pTransfer(test::meta(48), A, B, kEur, 450, "p2p:1")));

  auto legs = legsOfTx(m, "b1");
  for (const auto& l : legsOfTx(m, "w1"))
    legs.push_back(l);
  const casino::RollbackArgs rb{ .player = A, .unit = kEur, .aggregator = kAgg, .roundId = "r1", .aggregatorTxId = "rb1", .targetTxIds = { "b1", "w1" }, .legs = legs };
  expectPosted(m.ledger.post(casino::rollback(test::meta(77), rb)));
  // The win (500) goes back, the stake (100) comes back: -400 for a player holding 50.
  EXPECT_EQ(m.available(A), 0);
  EXPECT_EQ(m.ledger.balanceOf(playerKey(acct::PlayerReceivable, A, kEur)), -350);
  EXPECT_EQ(m.ledger.balanceOf(clearing()), 0);
  expectClean(m);
}

// --- Casino bonus wallet v2 ----------------------------------------------------------------------

namespace
{
using namespace casino::wallet;

const Owner kOwner{ .player = A, .unit = kEur, .bonusId = "bonus-1" };

AccountKey principal()
{
  return playerKey(acct::PlayerRestricted, A, kEur, "bonus-1");
}
AccountKey held()
{
  return playerKey(acct::PlayerBonusWinnings, A, kEur, "bonus-1");
}
AccountKey allowance()
{
  return playerKey(acct::BonusAllowance, A, allowanceUnit(kEur), "bonus-1");
}
AccountKey forfeit()
{
  return houseKey(acct::HouseBonusForfeit, kEur);
}

void activateWithDeposit(MemoryLedger& m, Amount deposit, Amount cap)
{
  m.fund(A, deposit);
  expectPosted(m.ledger.post(reserveDeposit(test::meta(5), A, kEur, "dep-1", deposit)));
  const ActivateArgs act{ .owner = kOwner, .depositUuid = std::string("dep-1"), .cashoutCap = cap };
  expectPosted(m.ledger.post(activate(test::meta(93), act)));
}

PostOutcome walletWin(MemoryLedger& m, const std::string& tx, Amount amount)
{
  const WinArgs w{ .owner = kOwner, .aggregator = kAgg, .roundId = "r-" + tx, .aggregatorTxId = tx, .amount = amount };
  return m.ledger.post(casino::wallet::win(test::meta(75), w));
}
} // namespace

TEST(Wallet, DepositReservationBecomesThePrincipal)
{
  MemoryLedger m;
  activateWithDeposit(m, 1000, 5000);
  EXPECT_EQ(m.available(A), 0);
  EXPECT_EQ(m.ledger.balanceOf(principal()), 1000);
  EXPECT_EQ(m.ledger.balanceOf(allowance()), 5000);
  EXPECT_EQ(m.ledger.post(releaseDeposit(test::meta(5), A, kEur, "dep-1")).result, PostResult::PreconditionFailed) << "a bonus took it";
}

TEST(Wallet, OneLiveBonusPerPlayer)
{
  MemoryLedger m;
  activateWithDeposit(m, 100, 500);
  const ActivateArgs second{ .owner = Owner{ .player = A, .unit = kUsd, .bonusId = "bonus-2" } };
  EXPECT_EQ(m.ledger.post(activate(test::meta(93), second)).result, PostResult::PreconditionFailed);
}

TEST(Wallet, StakesSpendPrincipalThenFreeMoneyThenHeldWinnings)
{
  MemoryLedger m;
  activateWithDeposit(m, 1000, 5000);
  m.fund(A, 500);
  expectPosted(walletWin(m, "w1", 300));
  EXPECT_EQ(m.ledger.balanceOf(held()), 300);
  const StakeArgs bet{ .owner = kOwner, .aggregator = kAgg, .roundId = "r", .aggregatorTxId = "s1", .stake = 1700 };
  expectPosted(m.ledger.post(stake(test::meta(74), bet)));
  EXPECT_EQ(m.ledger.balanceOf(principal()), 0);
  EXPECT_EQ(m.available(A), 0);
  EXPECT_EQ(m.ledger.balanceOf(held()), 100);

  const StakeArgs wagering{ .owner = kOwner, .aggregator = kAgg, .roundId = "r", .aggregatorTxId = "s2", .stake = 1000, .partial = true };
  expectPosted(m.ledger.post(stake(test::meta(94), wagering)));
  EXPECT_EQ(m.ledger.balanceOf(held()), 0) << "the casino covers the rest from the bonus balance";

  // Rolling the first stake back while the bonus is live puts every part back where it was.
  const casino::RollbackArgs rb{ .player = A, .unit = kEur, .aggregator = kAgg, .roundId = "r", .aggregatorTxId = "rb", .bonusId = std::string("bonus-1"), .targetTxIds = { "s1" }, .legs = legsOfTx(m, "s1") };
  expectPosted(m.ledger.post(casino::rollback(test::meta(76), rb)));
  EXPECT_EQ(m.ledger.balanceOf(principal()), 1000);
  EXPECT_EQ(m.available(A), 500);
  EXPECT_EQ(m.ledger.balanceOf(held()), 200);
  expectClean(m);
}

TEST(Wallet, CompletionReleasesWithinTheCapAndUnlocksThePrincipal)
{
  // The policy's worked example: D 1000, held 2500, bonus 4000, cap 5000 → 2500 + 2500 released,
  // 1500 of bonus money forfeited (it is the casino's), 6000 available.
  MemoryLedger m;
  activateWithDeposit(m, 1000, 5000);
  expectPosted(walletWin(m, "w1", 2500));
  const SettleArgs done{ .owner = kOwner, .campaign = "welcome", .externalId = "bonus-1", .bonusBalance = 4000 };
  expectPosted(m.ledger.post(settle(test::meta(93), done)));
  EXPECT_EQ(m.available(A), 6000);
  EXPECT_EQ(m.ledger.balanceOf(houseKey(acct::HouseBonusExpense, kEur, "welcome")), -2500);
  EXPECT_EQ(m.ledger.balanceOf(allowance()), 0);
  EXPECT_FALSE(isOpen(m, held()));
  EXPECT_FALSE(isOpen(m, principal()));

  // A late win after completion: nothing left of the allowance, so it is forfeited.
  expectPosted(walletWin(m, "w2", 100));
  EXPECT_EQ(m.ledger.balanceOf(forfeit()), 100);
  // A late settle pays nothing either.
  const SettleArgs late{ .owner = kOwner, .campaign = "welcome", .externalId = "late-1", .bonusBalance = 50 };
  EXPECT_EQ(m.ledger.post(settle(test::meta(93), late)).result, PostResult::NothingToPost);
  expectClean(m);
}

TEST(Wallet, CancellationForfeitsHeldWinningsAndFreesTheSlot)
{
  MemoryLedger m;
  activateWithDeposit(m, 1000, 5000);
  expectPosted(walletWin(m, "w1", 300));
  const SettleArgs cancel{ .owner = kOwner, .campaign = "welcome", .externalId = "wallet-cancel", .completed = false };
  expectPosted(m.ledger.post(settle(test::meta(96), cancel)));
  EXPECT_EQ(m.available(A), 1000);
  EXPECT_EQ(m.ledger.balanceOf(forfeit()), 300);
  EXPECT_FALSE(isOpen(m, allowance()));

  // A win after the cancel is forfeited; rolling it back takes it from the forfeit.
  expectPosted(walletWin(m, "w2", 40));
  const casino::RollbackArgs rb{ .player = A, .unit = kEur, .aggregator = kAgg, .roundId = "r", .aggregatorTxId = "rb", .bonusId = std::string("bonus-1"), .targetTxIds = { "w2" }, .legs = legsOfTx(m, "w2") };
  expectPosted(m.ledger.post(casino::rollback(test::meta(77), rb)));
  EXPECT_EQ(m.ledger.balanceOf(forfeit()), 300);
  EXPECT_EQ(m.available(A), 1000);

  const ActivateArgs next{ .owner = Owner{ .player = A, .unit = kEur, .bonusId = "bonus-2" } };
  expectPosted(m.ledger.post(activate(test::meta(93), next)));
  expectClean(m);
}

TEST(Wallet, PokerWinningsAreHeldWhileTheBonusIsLive)
{
  MemoryLedger m;
  activateWithDeposit(m, 100, 500);
  m.fund(A, 70);
  expectPosted(m.ledger.post(hold(test::meta(24), kOwner, 70, "poker/t1/h1/24")));
  EXPECT_EQ(m.ledger.balanceOf(held()), 70);
  EXPECT_EQ(m.available(A), 0);
}

// --- Payments, managed players, FX, openings -----------------------------------------------------

TEST(PaymentsCompat, WithdrawalWithAConfirmedForfeiture)
{
  MemoryLedger m;
  m.fund(A, 100);
  payments::WithdrawalArgs w;
  w.player          = A;
  w.unit            = kEur;
  w.provider        = "Skrill";
  w.amount          = 60;
  w.transactionUuid = "wd-1";
  w.bonusForfeiture = 10;
  expectPosted(m.ledger.post(payments::withdrawalRequest(test::meta(41), w)));
  EXPECT_EQ(m.available(A), 30);
  EXPECT_EQ(m.ledger.balanceOf(playerKey(acct::PlayerPendingWithdrawal, A, kEur)), 60);
  EXPECT_EQ(m.ledger.balanceOf(houseKey(acct::HouseBonusForfeit, kEur)), 10);
}

TEST(ManagedCompat, FlushTakesEverythingUnderTheLock)
{
  MemoryLedger m;
  expectPosted(m.ledger.post(promo::managedFloat(test::meta(78), A, kEur, 70, "top-up:1")));
  expectPosted(m.ledger.post(promo::managedFlush(test::meta(79), A, kEur, "flush:1")));
  EXPECT_EQ(m.available(A), 0);
  EXPECT_EQ(m.ledger.post(promo::managedFlush(test::meta(79), A, kEur, "flush:2")).result, PostResult::NothingToPost);
}

TEST(FxCompat, ConversionBooksBothHalves)
{
  MemoryLedger m;
  m.fund(A, 100);
  const fx::ConvertArgs c{ .player = A, .from = kEur, .fromAmount = 100, .to = kUsd, .toAmount = 110, .idempotencyKey = "fx:1" };
  expectPosted(m.ledger.post(fx::convert(test::meta(5), c)));
  EXPECT_EQ(m.available(A, kEur), 0);
  EXPECT_EQ(m.available(A, kUsd), 110);
  expectClean(m);
}

TEST(OpeningsCompat, AStartingGrantAndAPresavedBalanceOnTheSameAccount)
{
  MemoryLedger m;
  const AccountKey play = playerKey(acct::PlayerAvailable, A, test::kPlay);
  expectPosted(m.ledger.post(ops::openingBalance(test::meta(1), play, 1000, "initial:1")));
  expectPosted(m.ledger.post(ops::openingBalance(test::meta(83), play, 250, "presaved:1")));
  EXPECT_EQ(m.ledger.balanceOf(play), 1250);
}

// --- Withdrawal revision (HANDOVER D-R4) ---------------------------------------------------------

TEST(WithdrawalRevision, IsTheLatestWithdrawalRequestEntry)
{
  MemoryLedger m;
  m.fund(A, 1000);
  EXPECT_EQ(m.ledger.latestEntryOf(A, acct::PlayerPendingWithdrawal, tpl::WithdrawalRequest), std::nullopt);
  const payments::WithdrawalArgs first{ .player = A, .unit = kEur, .provider = "Skrill", .amount = 100, .transactionUuid = "w1" };
  const auto one = m.ledger.post(payments::withdrawalRequest(test::meta(41), first));
  expectPosted(one);
  EXPECT_EQ(m.ledger.latestEntryOf(A, acct::PlayerPendingWithdrawal, tpl::WithdrawalRequest), one.entryId);
  const payments::WithdrawalArgs second{ .player = A, .unit = kEur, .provider = "Skrill", .amount = 50, .transactionUuid = "w2" };
  const auto two = m.ledger.post(payments::withdrawalRequest(test::meta(41), second));
  expectPosted(two);
  EXPECT_EQ(m.ledger.latestEntryOf(A, acct::PlayerPendingWithdrawal, tpl::WithdrawalRequest), two.entryId);
  EXPECT_EQ(m.ledger.latestEntryOf(B, acct::PlayerPendingWithdrawal, tpl::WithdrawalRequest), std::nullopt);
}
