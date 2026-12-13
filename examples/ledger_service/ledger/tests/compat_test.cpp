// The operations account_service performs today, posted through the ledger (COMPATIBILITY.md):
// hand results as per-player nets, bonuses to a table, seating with the rejoin rule, partial
// cashouts, tournaments with a pool and chips, partial casino bets, zero wins, rollbacks, the casino
// bonus wallet v2, a withdrawal with a confirmed forfeiture, managed flushes, FX and openings.

#include "BalanceAdjustedValidator.hpp"
#include "CasinoBetPlacedValidator.hpp"
#include "CasinoBonusActivatedValidator.hpp"
#include "CasinoBonusSettledValidator.hpp"
#include "CasinoBonusWinHeldValidator.hpp"
#include "CasinoDepositReleasedValidator.hpp"
#include "CasinoDepositReservedValidator.hpp"
#include "CasinoRolledBackValidator.hpp"
#include "CasinoWinPaidValidator.hpp"
#include "CurrencyConvertedValidator.hpp"
#include "ManagedFlushedValidator.hpp"
#include "ManagedToppedUpValidator.hpp"
#include "P2pTransferredValidator.hpp"
#include "PokerBoughtInValidator.hpp"
#include "PokerCashedOutValidator.hpp"
#include "PokerHandNetsSettledValidator.hpp"
#include "PokerRakebackPaidValidator.hpp"
#include "PokerWaitlistReservedValidator.hpp"
#include "PromoCreditedValidator.hpp"
#include "TournamentBoughtInValidator.hpp"
#include "TournamentCashedOutValidator.hpp"
#include "TournamentClosedValidator.hpp"
#include "TournamentPrizeAwardedValidator.hpp"
#include "TournamentRefundedValidator.hpp"
#include "WithdrawalPaidValidator.hpp"
#include "WithdrawalRequestedValidator.hpp"
#include "test_support.h"

#include <cmath>
#include <limits>
#include <string>
#include <vector>

#include <gtest/gtest.h>

using namespace ledger;
using namespace ledger::chart;
using namespace ledger::templates;
using ledger::test::fundsJson;
using ledger::test::kEur;
using ledger::test::kUsd;
using ledger::test::MemoryLedger;
using ledger::test::moneyJson;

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

// JSON of a request's parts: a quoted text and a number (Funds and MoneyConfig: fundsJson, moneyJson).
std::string q(const std::string& text)
{
  return "\"" + text + "\"";
}

std::string n(const std::uint64_t number)
{
  return std::to_string(number);
}

// A reason as a request carries it (the posting's own reason is the meta's).
std::string reason(const UpdateBalanceReason r)
{
  return n(ledger_api::toInt(r));
}

void seat(MemoryLedger& m, OwnerId p, Amount chips, const std::string& table = "t1")
{
  m.fund(p, chips);
  const auto request =
    test::request<PokerBoughtInValidator>(R"({"player_id":)" + n(p) + R"(,"idempotency_key":)" + q("buyin:" + table + ":" + n(p)) + R"(,"reason_id":)" +
                                          reason(UpdateBalanceReason::BuyIn) + R"(,"table_id":)" + q(table) + R"(,"funds":)" + fundsJson(kEur, chips) + "}");
  expectPosted(m.ledger.post(poker::boughtIn(test::meta(UpdateBalanceReason::BuyIn), request)));
}

bool isOpen(const MemoryLedger& m, const AccountKey& k)
{
  const auto a = m.account(k);
  return !a || a->status == AccountStatus::Open;
}

// One player's part in a hand (HandPlayer).
std::string handPlayer(OwnerId p, const Unit& u, Amount net, Amount participation = 0, bool leftTable = false)
{
  return R"({"player_id":)" + n(p) + R"(,"net":)" + fundsJson(u, net) + R"(,"participation":)" + std::to_string(participation) + R"(,"left_table":)" +
         (leftTable ? "true" : "false") + "}";
}

// A hand at `table` as the game server reports it: its rake and its players (handPlayer()).
PokerHandNetsSettled handOf(const std::string& table, const std::string& hand, const Unit& u, Amount rake, const std::vector<std::string>& players)
{
  std::string list;
  for (const auto& p : players)
  {
    list += (list.empty() ? "" : ",") + p;
  }
  return test::request<PokerHandNetsSettledValidator>(R"({"table_id":)" + q(table) + R"(,"hand_id":)" + q(hand) + R"(,"rake":)" + fundsJson(u, rake) +
                                                      R"(,"players":[)" + list + R"(],"reason_id":)" + reason(UpdateBalanceReason::WinLoss) + "}");
}

// `p` reserves `amount` of available for waitlist entry `entry`.
PostOutcome reserve(MemoryLedger& m, OwnerId p, const std::string& entry, Amount amount)
{
  return m.ledger.post(poker::waitlistReserved(test::meta(UpdateBalanceReason::WaitlistReserve),
                                               test::request<PokerWaitlistReservedValidator>(R"({"player_id":)" + n(p) + R"(,"idempotency_key":)" +
                                                                                             q("reserve:" + entry) + R"(,"waitlist_entry_id":)" + q(entry) +
                                                                                             R"(,"funds":)" + fundsJson(kEur, amount) + "}")));
}

// `p` is seated at `table` from waitlist entry `entry` with `chips` (EUR).
PostOutcome seatFrom(MemoryLedger& m, OwnerId p, const std::string& entry, const std::string& table, Amount chips)
{
  return m.ledger.post(
    poker::boughtIn(test::meta(UpdateBalanceReason::BuyIn),
                    test::request<PokerBoughtInValidator>(R"({"player_id":)" + n(p) + R"(,"idempotency_key":)" + q("seat:" + entry) + R"(,"reason_id":)" +
                                                          reason(UpdateBalanceReason::BuyIn) + R"(,"table_id":)" + q(table) + R"(,"funds":)" +
                                                          fundsJson(kEur, chips) + R"(,"waitlist_entry_id":)" + q(entry) + "}")));
}

// `p` takes `chips` (EUR) off table t1.
PostOutcome cashOut(MemoryLedger& m, OwnerId p, Amount chips, const std::string& key)
{
  return m.ledger.post(
    poker::cashedOut(test::meta(UpdateBalanceReason::Cashout),
                     test::request<PokerCashedOutValidator>(R"({"player_id":)" + n(p) + R"(,"idempotency_key":)" + q(key) + R"(,"reason_id":)" +
                                                            reason(UpdateBalanceReason::Cashout) + R"(,"table_id":"t1","money_config":)" + moneyJson(kEur) +
                                                            R"(,"funds":)" + fundsJson(kEur, chips) + "}")));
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
  const auto hand = handOf("t1", "h1", kEur, 3, {handPlayer(alice, kEur, -50, 1'875'000), handPlayer(bob, kEur, -30, 1'125'000), handPlayer(carol, kEur, 77)});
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
  const auto hand = handOf("t1", "h2", kEur, 2, {handPlayer(alice, kEur, -40, 1, true), handPlayer(bob, kEur, 38, 1, true)});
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
  const auto hand = handOf("t1", "h3", kEur, 2, {handPlayer(alice, kEur, 48, 1), handPlayer(bob, kEur, -50, 1)});
  const auto spec = poker::handNetsSettled(test::meta(UpdateBalanceReason::ShowdownWinLoss), hand);
  ASSERT_TRUE(spec.ok()) << spec.error;
  expectPosted(m.ledger.post(*spec.value));
  EXPECT_EQ(m.balance(inPlay(alice)), 49);
  expectClean(m);
}

TEST(HandFromNets, RefusesResultsThatDontBalance)
{
  const auto unbalanced = handOf("t1", "h", kEur, 0, {handPlayer(alice, kEur, -10), handPlayer(bob, kEur, 9)});
  EXPECT_FALSE(poker::handNetsSettled(test::meta(UpdateBalanceReason::WinLoss), unbalanced).ok());
  const auto twice = handOf("t1", "h", kEur, 0, {handPlayer(alice, kEur, -10), handPlayer(alice, kEur, 10)});
  EXPECT_FALSE(poker::handNetsSettled(test::meta(UpdateBalanceReason::WinLoss), twice).ok());
  const auto nobodyRaked = handOf("t1", "h", kEur, 1, {handPlayer(alice, kEur, -10), handPlayer(bob, kEur, 9)});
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
  const auto hand = handOf("t1", "hp", kEur, 1, {handPlayer(alice, kEur, -10, third), handPlayer(bob, kEur, -10, third), handPlayer(carol, kEur, 19, third)});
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
  expectPosted(reserve(m, alice, "e1", 100));
  expectPosted(seatFrom(m, alice, "e1", "t1", 80));
  EXPECT_EQ(m.balance(inPlay(alice)), 80);
  EXPECT_EQ(m.available(alice), 70);
  EXPECT_FALSE(isOpen(m, playerKey(AccountType::PlayerInWaitlist, alice, kEur, "e1")));

  expectPosted(reserve(m, alice, "e2", 50));
  expectPosted(seatFrom(m, alice, "e2", "t2", 60));
  EXPECT_EQ(m.balance(inPlay(alice, "t2")), 60);
  EXPECT_EQ(m.available(alice), 10);
}

TEST(Cashout, PartOfTheStackAndThenTheRestClosesTheTable)
{
  MemoryLedger m;
  seat(m, alice, 100);
  expectPosted(cashOut(m, alice, 30, "cashout:1"));
  EXPECT_EQ(m.balance(inPlay(alice)), 70);
  EXPECT_TRUE(isOpen(m, inPlay(alice)));
  expectPosted(cashOut(m, alice, 70, "cashout:2"));
  EXPECT_FALSE(isOpen(m, inPlay(alice)));
  EXPECT_EQ(m.available(alice), 100);
}

TEST(TableBonuses, RakebackAndPromotionsCanGoToTheChips)
{
  MemoryLedger m;
  seat(m, alice, 100);
  expectPosted(m.ledger.post(
    poker::rakebackPaid(test::meta(UpdateBalanceReason::Rakeback),
                        test::request<PokerRakebackPaidValidator>(R"({"player_id":)" + n(alice) + R"(,"idempotency_key":"rakeback:h1:1","funds":)" +
                                                                  fundsJson(kEur, 5) + R"(,"table_id":"t1"})"))));
  expectPosted(m.ledger.post(
    promo::credited(test::meta(UpdateBalanceReason::KickStarterBonus),
                    test::request<PromoCreditedValidator>(R"({"player_id":)" + n(alice) + R"(,"idempotency_key":"kick:h1:1","reason_id":)" +
                                                          reason(UpdateBalanceReason::KickStarterBonus) + R"(,"campaign_id":"kickstarter","funds":)" +
                                                          fundsJson(kEur, 7) + R"(,"table_id":"t1"})"))));
  EXPECT_EQ(m.balance(inPlay(alice)), 112);
  EXPECT_EQ(m.available(alice), 0);
}

// --- Tournaments ---------------------------------------------------------------------------------

namespace
{

// `p` registers for `tournament` at session `session`: buy-in and fee in EUR, chips in kChips; from
// waitlist entry `entry` when given. The key is the one the template made before requests carried one.
TournamentBoughtIn registration(OwnerId p,
                                const std::string& tournament,
                                const std::string& session,
                                Amount buyIn,
                                Amount fee,
                                Amount chips,
                                const std::optional<std::string>& entry = std::nullopt)
{
  return test::request<TournamentBoughtInValidator>(
    R"({"player_id":)" + n(p) + R"(,"idempotency_key":)" + q("tournament:" + tournament + ":buy_in:" + n(p)) + R"(,"tournament_id":)" + q(tournament) +
    R"(,"session_id":)" + q(session) + (entry ? R"(,"waitlist_entry_id":)" + q(*entry) : std::string()) + R"(,"buy_in":)" + fundsJson(kEur, buyIn) +
    R"(,"fee":)" + fundsJson(kEur, fee) + R"(,"chips":)" + fundsJson(kChips, chips) + R"(,"reason_id":)" + reason(UpdateBalanceReason::BuyIn) + "}");
}

TournamentClosed closing(const std::string& tournament)
{
  return test::request<TournamentClosedValidator>(R"({"money_config":)" + moneyJson(kEur) + R"(,"tournament_id":)" + q(tournament) + R"(,"chip_config":)" +
                                                  moneyJson(kChips) + "}");
}

} // namespace

TEST(Tournament, PoolFeeAndChipsFromBuyInToClose)
{
  MemoryLedger m;
  m.fund(alice, 110);
  expectPosted(reserve(m, alice, "e1", 110));
  expectPosted(m.ledger.post(tournament::boughtIn(test::meta(UpdateBalanceReason::BuyIn), registration(alice, "T1", "tt1", 100, 10, 1500, "e1"))));
  m.fund(bob, 110);
  expectPosted(m.ledger.post(tournament::boughtIn(test::meta(UpdateBalanceReason::BuyIn), registration(bob, "T1", "tt1", 100, 10, 1500))));
  const AccountKey pool = houseKey(AccountType::TournamentPool, kEur, "T1");
  EXPECT_EQ(m.balance(pool), 200);
  EXPECT_EQ(m.balance(houseKey(AccountType::HouseFeeIncome, kEur, "0")), 20);
  EXPECT_EQ(m.balance(inPlay(alice, "tt1", kChips)), 1500);
  EXPECT_FALSE(isOpen(m, playerKey(AccountType::PlayerInWaitlist, alice, kEur, "e1")));

  // A hand in chips: A busts and leaves.
  const auto hand = handOf("tt1", "th1", kChips, 0, {handPlayer(alice, kChips, -1500, 0, true), handPlayer(bob, kChips, 1500)});
  const auto spec = poker::handNetsSettled(test::meta(UpdateBalanceReason::ShowdownWinLoss), hand);
  ASSERT_TRUE(spec.ok()) << spec.error;
  expectPosted(m.ledger.post(*spec.value));
  EXPECT_FALSE(isOpen(m, inPlay(alice, "tt1", kChips)));

  // B wins: chips burned, a prize above the pool (the house covers the overlay), the tournament closes.
  expectPosted(m.ledger.post(tournament::cashedOut(
    test::meta(UpdateBalanceReason::TournamentCashout),
    test::request<TournamentCashedOutValidator>(
      R"({"player_id":)" + n(bob) + R"(,"idempotency_key":"T1:burn:2","tournament_id":"T1","session_id":"tt1","money_config":)" + moneyJson(kChips) + "}"))));
  expectPosted(
    m.ledger.post(tournament::prizeAwarded(test::meta(UpdateBalanceReason::AwardTournamentPrizes),
                                           test::request<TournamentPrizeAwardedValidator>(
                                             R"({"player_id":)" + n(bob) + R"(,"tournament_id":"T1","prize_id":"1","funds":)" + fundsJson(kEur, 250) + "}"))));
  EXPECT_EQ(m.available(bob), 250);
  EXPECT_EQ(m.balance(houseKey(AccountType::HouseOverlayExpense, kEur)), -50);
  // The prize emptied the pool: closing moves nothing, but closes the pool and the chip issuer.
  const auto closed = m.ledger.post(tournament::closed(test::meta(UpdateBalanceReason::AwardTournamentPrizes), closing("T1")));
  EXPECT_EQ(closed.result, PostingResult::NothingToPost) << closed.message;
  EXPECT_EQ(closed.closed.size(), 2u);
  EXPECT_EQ(m.ledger.post(tournament::closed(test::meta(UpdateBalanceReason::AwardTournamentPrizes), closing("T1"))).result, PostingResult::NothingToPost)
    << "repeatable";
  EXPECT_FALSE(isOpen(m, pool));
  EXPECT_FALSE(isOpen(m, houseKey(AccountType::TournamentChipIssuer, kChips, "T1")));
  expectClean(m);
}

TEST(Tournament, RefundReturnsBuyInAndFeeAndBurnsTheChips)
{
  MemoryLedger m;
  m.fund(carol, 55);
  expectPosted(m.ledger.post(tournament::boughtIn(test::meta(UpdateBalanceReason::BuyIn), registration(carol, "T2", "tt2", 50, 5, 1000))));
  const auto back = test::request<TournamentRefundedValidator>(
    R"({"player_id":)" + n(carol) + R"(,"idempotency_key":)" + q("tournament:T2:refund:" + n(carol)) + R"(,"tournament_id":"T2","session_id":"tt2","buy_in":)" +
    fundsJson(kEur, 50) + R"(,"fee":)" + fundsJson(kEur, 5) + R"(,"reason_id":)" + reason(UpdateBalanceReason::TournamentLogicErrorRestore) +
    R"(,"chip_config":)" + moneyJson(kChips) + "}");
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
  expectPosted(m.ledger.post(tournament::boughtIn(test::meta(UpdateBalanceReason::BuyIn), registration(carol, "T3", "tt3", 10, 0, 100))));
  EXPECT_EQ(m.ledger.post(tournament::closed(test::meta(UpdateBalanceReason::AwardTournamentPrizes), closing("T3"))).result, PostingResult::PreconditionFailed);
}

// --- Casino --------------------------------------------------------------------------------------

namespace
{
const std::string kAgg = "slotegrator";

AccountKey clearing()
{
  return houseKey(AccountType::CasinoAggregatorClearing, kEur, kAgg);
}

// A casino round's fields (CasinoRound) for callback `tx` of round `roundId`, with the bonus that
// owns it, if any.
std::string
roundJson(OwnerId p, const std::string& roundId, const std::string& tx, UpdateBalanceReason why, const std::optional<std::string>& bonus = std::nullopt)
{
  return R"({"player_id":)" + n(p) + R"(,"aggregator_id":)" + q(kAgg) + R"(,"round_id":)" + q(roundId) + R"(,"aggregator_tx_id":)" + q(tx) +
         (bonus ? R"(,"bonus_id":)" + q(*bonus) : std::string()) + R"(,"reason_id":)" + reason(why);
}

PostOutcome
bet(MemoryLedger& m, OwnerId p, const std::string& roundId, const std::string& tx, Amount stake, bool partial, const std::optional<std::string>& bonus)
{
  const UpdateBalanceReason why = partial ? UpdateBalanceReason::CasinoWageringBet : UpdateBalanceReason::CasinoBet;
  return m.ledger.post(casino::betPlaced(test::meta(why),
                                         test::request<CasinoBetPlacedValidator>(roundJson(p, roundId, tx, why, bonus) + R"(,"stake":)" +
                                                                                 fundsJson(kEur, stake) + (partial ? R"(,"partial":true})" : "}"))));
}

PostOutcome win(MemoryLedger& m, OwnerId p, const std::string& roundId, const std::string& tx, Amount amount, const std::optional<std::string>& bonus)
{
  return m.ledger.post(casino::winPaid(
    test::meta(UpdateBalanceReason::CasinoWin),
    test::request<CasinoWinPaidValidator>(roundJson(p, roundId, tx, UpdateBalanceReason::CasinoWin, bonus) + R"(,"funds":)" + fundsJson(kEur, amount) + "}")));
}

PostOutcome realBet(MemoryLedger& m, OwnerId p, const std::string& tx, Amount stake, bool partial = false)
{
  return bet(m, p, "r-" + tx, tx, stake, partial, std::nullopt);
}

PostOutcome realWin(MemoryLedger& m, OwnerId p, const std::string& tx, Amount amount)
{
  return win(m, p, "r-" + tx, tx, amount, std::nullopt);
}

// What a rollback of the callbacks `txs` acts on: their legs and their entries, as the handler
// looks them up.
struct Targets
{
  std::vector<casino::RolledBack> legs = {};
  std::vector<JournalEntryId> entries  = {};
};

Targets targetsOf(MemoryLedger& m, const std::vector<std::string>& txs)
{
  Targets out;
  for (const auto& tx : txs)
  {
    const auto entries = m.entriesByLink(Link{.type = LinkType::AggregatorTx, .ref = tx});
    EXPECT_EQ(entries.size(), 1u);
    const auto entry = test::itemAt(entries, 0);
    if (!entry)
    {
      continue;
    }
    const auto legs = casino::legsOf(*entry,
                                     [&](AccountId id) noexcept -> std::optional<AccountKey>
                                     {
                                       const auto a = m.storage->account(id);
                                       return a.ok() && a.value ? std::optional<AccountKey>(ledger::rows::key(*a.value)) : std::nullopt;
                                     });
    out.legs.insert(out.legs.end(), legs.begin(), legs.end());
    out.entries.push_back(entry->id().value());
  }
  return out;
}

// Rolls back the callbacks `txs` (EUR) with callback `tx` of round `roundId`.
PostOutcome rollBack(MemoryLedger& m,
                     UpdateBalanceReason why,
                     const std::string& roundId,
                     const std::string& tx,
                     const std::vector<std::string>& txs,
                     const std::optional<std::string>& bonus = std::nullopt)
{
  std::string ids;
  for (const auto& t : txs)
  {
    ids += (ids.empty() ? "" : ",") + q(t);
  }
  const auto targets = targetsOf(m, txs);
  const auto request = test::request<CasinoRolledBackValidator>(roundJson(alice, roundId, tx, why, bonus) + R"(,"money_config":)" + moneyJson(kEur) +
                                                                R"(,"target_tx_ids":[)" + ids + "]}");
  return m.ledger.post(casino::rolledBack(test::meta(why), request, targets.legs, targets.entries));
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
  expectPosted(
    m.ledger.post(p2p::transferred(test::meta(UpdateBalanceReason::TransferMoneyP2P),
                                   test::request<P2pTransferredValidator>(R"({"from_player_id":)" + n(alice) + R"(,"to_player_id":)" + n(bob) + R"(,"funds":)" +
                                                                          fundsJson(kEur, 450) + R"(,"idempotency_key":"p2p:1"})"))));

  expectPosted(rollBack(m, UpdateBalanceReason::CasinoRollback, "r1", "rb1", {"b1", "w1"}));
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

const std::string kBonus   = "bonus-1";
const std::string kDeposit = test::uuid(1); // the qualifying deposit's transaction

AccountKey principal()
{
  return playerKey(AccountType::PlayerBonusDeposit, alice, kEur, kBonus);
}

AccountKey held()
{
  return playerKey(AccountType::PlayerBonusWinnings, alice, kEur, kBonus);
}

AccountKey allowance()
{
  return playerKey(AccountType::BonusAllowance, alice, allowanceUnit(kEur), kBonus);
}

AccountKey forfeit()
{
  return houseKey(AccountType::HouseBonusForfeit, kEur);
}

// Activates `bonus` of alice in `u`, with its cash-out cap and qualifying deposit when given.
PostOutcome
activate(MemoryLedger& m, const std::string& bonus, const Unit& u, const std::optional<Amount>& cap, const std::optional<std::string>& deposit = std::nullopt)
{
  return m.ledger.post(
    bonusActivated(test::meta(UpdateBalanceReason::CasinoBonusCompleted),
                   test::request<CasinoBonusActivatedValidator>(R"({"player_id":)" + n(alice) + R"(,"bonus_id":)" + q(bonus) +
                                                                (deposit ? R"(,"deposit_id":)" + q(*deposit) : std::string()) + R"(,"money_config":)" +
                                                                moneyJson(u) + (cap ? R"(,"cashout_cap":)" + fundsJson(u, *cap) : std::string()) + "}")));
}

void activateWithDeposit(MemoryLedger& m, Amount deposit, Amount cap)
{
  m.fund(alice, deposit);
  expectPosted(m.ledger.post(depositReserved(test::meta(UpdateBalanceReason::DepositApproveByPp),
                                             test::request<CasinoDepositReservedValidator>(R"({"player_id":)" + n(alice) + R"(,"deposit_id":)" + q(kDeposit) +
                                                                                           R"(,"funds":)" + fundsJson(kEur, deposit) + "}"))));
  expectPosted(activate(m, kBonus, kEur, cap, kDeposit));
}

PostOutcome walletWin(MemoryLedger& m, const std::string& tx, Amount amount)
{
  return win(m, alice, "r-" + tx, tx, amount, kBonus);
}

// The casino settles kBonus: `completed` or cancelled, with the bonus balance it settles.
PostOutcome settle(MemoryLedger& m, UpdateBalanceReason why, const std::string& settlementId, Amount bonusBalance, bool completed)
{
  return m.ledger.post(
    bonusSettled(test::meta(why),
                 test::request<CasinoBonusSettledValidator>(R"({"player_id":)" + n(alice) + R"(,"bonus_id":)" + q(kBonus) +
                                                            R"(,"campaign_id":"welcome","settlement_id":)" + q(settlementId) + R"(,"bonus_balance":)" +
                                                            fundsJson(kEur, bonusBalance) + R"(,"completed":)" + (completed ? "true" : "false") + "}")));
}
} // namespace

TEST(Wallet, DepositReservationBecomesThePrincipal)
{
  MemoryLedger m;
  activateWithDeposit(m, 1000, 5000);
  EXPECT_EQ(m.available(alice), 0);
  EXPECT_EQ(m.balance(principal()), 1000);
  EXPECT_EQ(m.balance(allowance()), 5000);
  EXPECT_EQ(m.ledger
              .post(depositReleased(test::meta(UpdateBalanceReason::DepositApproveByPp),
                                    test::request<CasinoDepositReleasedValidator>(R"({"player_id":)" + n(alice) + R"(,"money_config":)" + moneyJson(kEur) +
                                                                                  R"(,"deposit_id":)" + q(kDeposit) + "}")))
              .result,
            PostingResult::PreconditionFailed)
    << "a bonus took it";
}

TEST(Wallet, OneLiveBonusPerPlayerAndCurrency)
{
  MemoryLedger m;
  activateWithDeposit(m, 100, 500);
  EXPECT_EQ(activate(m, "bonus-2", kEur, 500).result, PostingResult::PreconditionFailed) << "the EUR slot is taken";
  expectPosted(activate(m, "bonus-usd", kUsd, 500));
}

TEST(Wallet, StakesSpendPrincipalThenFreeMoneyThenHeldWinnings)
{
  MemoryLedger m;
  activateWithDeposit(m, 1000, 5000);
  m.fund(alice, 500);
  expectPosted(walletWin(m, "w1", 300));
  EXPECT_EQ(m.balance(held()), 300);
  expectPosted(bet(m, alice, "r", "s1", 1700, false, kBonus));
  EXPECT_EQ(m.balance(principal()), 0);
  EXPECT_EQ(m.available(alice), 0);
  EXPECT_EQ(m.balance(held()), 100);

  expectPosted(bet(m, alice, "r", "s2", 1000, true, kBonus));
  EXPECT_EQ(m.balance(held()), 0) << "the casino covers the rest from the bonus balance";

  // Rolling the first stake back while the bonus is live puts every part back where it was.
  expectPosted(rollBack(m, UpdateBalanceReason::CasinoRefund, "r", "rb", {"s1"}, kBonus));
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
  expectPosted(settle(m, UpdateBalanceReason::CasinoBonusCompleted, kBonus, 4000, true));
  EXPECT_EQ(m.available(alice), 6000);
  EXPECT_EQ(m.balance(houseKey(AccountType::HouseBonusExpense, kEur, "welcome")), -2500);
  EXPECT_EQ(m.balance(allowance()), 0);
  EXPECT_FALSE(isOpen(m, held()));
  EXPECT_FALSE(isOpen(m, principal()));

  // A late win after completion: nothing left of the allowance, so it is forfeited.
  expectPosted(walletWin(m, "w2", 100));
  EXPECT_EQ(m.balance(forfeit()), 100);
  // A late settle pays nothing either.
  EXPECT_EQ(settle(m, UpdateBalanceReason::CasinoBonusCompleted, "late-1", 50, true).result, PostingResult::NothingToPost);
  expectClean(m);
}

TEST(Wallet, CancellationForfeitsHeldWinningsAndFreesTheSlot)
{
  MemoryLedger m;
  activateWithDeposit(m, 1000, 5000);
  expectPosted(walletWin(m, "w1", 300));
  expectPosted(settle(m, UpdateBalanceReason::CasinoBonusForfeiture, "wallet-cancel", 0, false));
  EXPECT_EQ(m.available(alice), 1000);
  EXPECT_EQ(m.balance(forfeit()), 300);
  EXPECT_FALSE(isOpen(m, allowance()));

  // A win after the cancel is forfeited; rolling it back takes it from the forfeit.
  expectPosted(walletWin(m, "w2", 40));
  expectPosted(rollBack(m, UpdateBalanceReason::CasinoRollback, "r", "rb", {"w2"}, kBonus));
  EXPECT_EQ(m.balance(forfeit()), 300);
  EXPECT_EQ(m.available(alice), 1000);

  expectPosted(activate(m, "bonus-2", kEur, std::nullopt));
  expectClean(m);
}

TEST(Wallet, PokerWinningsAreHeldWhileTheBonusIsLive)
{
  MemoryLedger m;
  activateWithDeposit(m, 100, 500);
  m.fund(alice, 70);
  expectPosted(m.ledger.post(
    bonusWinHeld(test::meta(UpdateBalanceReason::ShowdownWinLoss),
                 test::request<CasinoBonusWinHeldValidator>(R"({"player_id":)" + n(alice) + R"(,"idempotency_key":"poker/t1/h1/24","reason_id":)" +
                                                            reason(UpdateBalanceReason::ShowdownWinLoss) + R"(,"bonus_id":)" + q(kBonus) + R"(,"funds":)" +
                                                            fundsJson(kEur, 70) + "}"))));
  EXPECT_EQ(m.balance(held()), 70);
  EXPECT_EQ(m.available(alice), 0);
}

// --- Payments, managed players, FX, openings -----------------------------------------------------

namespace
{
// A payment's fields (Payment) for `p` through Skrill (1, its clearing account "Skrill"): EUR
// `amount` of transaction `transactionId`, then `more` (",\"field\":…").
std::string skrillPayment(OwnerId p, Amount amount, const std::string& transactionId, const std::string& more = {})
{
  return R"({"player_id":)" + n(p) + R"(,"funds":)" + fundsJson(kEur, amount) + R"(,"provider":1,"transaction_id":)" + q(transactionId) + more + "}";
}

PostOutcome withdrawalRequest(MemoryLedger& m, OwnerId p, Amount amount, const std::string& transactionId, const std::string& more = {})
{
  return m.ledger.post(withdrawal::requested(test::meta(UpdateBalanceReason::WithdrawalRequestByPlayer),
                                             test::request<WithdrawalRequestedValidator>(skrillPayment(p, amount, transactionId, more))));
}
} // namespace

TEST(PaymentsCompat, WithdrawalWithAConfirmedForfeiture)
{
  MemoryLedger m;
  m.fund(alice, 100);
  expectPosted(withdrawalRequest(m, alice, 60, test::uuid(11), R"(,"bonus_forfeiture":)" + fundsJson(kEur, 10)));
  EXPECT_EQ(m.available(alice), 30);
  EXPECT_EQ(m.balance(playerKey(AccountType::PlayerPendingWithdrawal, alice, kEur)), 60);
  EXPECT_EQ(m.balance(houseKey(AccountType::HouseBonusForfeit, kEur)), 10);
}

TEST(ManagedCompat, FlushTakesEverythingUnderTheLock)
{
  MemoryLedger m;
  const auto flush = [&m](const std::string& key)
  {
    return m.ledger.post(managed::flushed(test::meta(UpdateBalanceReason::ManagedPlayerFlushBalance),
                                          test::request<ManagedFlushedValidator>(R"({"player_id":)" + n(alice) + R"(,"idempotency_key":)" + q(key) +
                                                                                 R"(,"money_config":)" + moneyJson(kEur) + "}")));
  };
  expectPosted(m.ledger.post(managed::toppedUp(
    test::meta(UpdateBalanceReason::ManagedPlayerTopUp),
    test::request<ManagedToppedUpValidator>(R"({"player_id":)" + n(alice) + R"(,"idempotency_key":"top-up:1","funds":)" + fundsJson(kEur, 70) + "}"))));
  expectPosted(flush("flush:1"));
  EXPECT_EQ(m.available(alice), 0);
  EXPECT_EQ(flush("flush:2").result, PostingResult::NothingToPost);
}

TEST(FxCompat, ConversionBooksBothHalves)
{
  MemoryLedger m;
  m.fund(alice, 100);
  expectPosted(m.ledger.post(
    currency::converted(test::meta(UpdateBalanceReason::DepositApproveByPp),
                        test::request<CurrencyConvertedValidator>(R"({"player_id":)" + n(alice) + R"(,"idempotency_key":"fx:1","from":)" +
                                                                  fundsJson(kEur, 100) + R"(,"to":)" + fundsJson(kUsd, 110) + R"(,"rate":"1.1"})"))));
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
                                             ledger::Funds{
                                               .unit   = play.unit,
                                               .amount = 1000,
                                             },
                                             "initial:1")));
  expectPosted(m.ledger.post(balance::opened(test::meta(UpdateBalanceReason::PresavedBalance),
                                             play,
                                             ledger::Funds{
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
  const auto one = withdrawalRequest(m, alice, 100, test::uuid(21));
  expectPosted(one);
  EXPECT_EQ(m.latestEntryOf(alice, AccountType::PlayerPendingWithdrawal, JournalTemplate::WithdrawalRequested), one.entryId);
  const auto two = withdrawalRequest(m, alice, 50, test::uuid(22));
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
  MemoryLedger m;

  EXPECT_EQ(m.ledger
              .post(balance::adjusted(test::staff(),
                                      test::request<BalanceAdjustedValidator>(R"({"player_id":)" + n(alice) + R"(,"idempotency_key":"adj-min","reason_id":)" +
                                                                              reason(UpdateBalanceReason::ManualBalanceEdit) + R"(,"funds":)" +
                                                                              fundsJson(kEur, kMin) + R"(,"actor":"admin:7","comment":"support ticket 42"})")))
              .result,
            PostingResult::Invalid)
    << "-INT64_MIN has no value";

  const withdrawal::Extras taxed{
    .tax =
      ledger::Funds{
        .unit   = kEur,
        .amount = kMax,
      },
    .taxCountry = "BR",
  };
  EXPECT_EQ(
    m.ledger
      .post(withdrawal::paid(
        test::meta(), test::request<WithdrawalPaidValidator>(skrillPayment(alice, 100, test::uuid(31), R"(,"fee_to_house":)" + fundsJson(kEur, kMax))), taxed))
      .result,
    PostingResult::Invalid)
    << "fee + tax would overflow";

  const auto nets = handOf("t9", "h9", kEur, 0, {handPlayer(alice, kEur, kMax, 1), handPlayer(bob, kEur, kMax, 1), handPlayer(carol, kEur, kMin, 1)});
  EXPECT_EQ(m.ledger.post(poker::handNetsSettled(test::meta(), nets)).result, PostingResult::Invalid) << "the nets' sum overflows";

  const Amount rake = kMax / 1'000'000 + 1;
  const auto raked  = handOf("t9", "h10", kEur, rake, {handPlayer(alice, kEur, -rake, 1), handPlayer(bob, kEur, 0, 1)});
  EXPECT_EQ(m.ledger.post(poker::handNetsSettled(test::meta(), raked)).result, PostingResult::Invalid) << "rake x 10^6 overflows";
  expectClean(m);
}
