// The operations account_service performs today, posted through the ledger (COMPATIBILITY.md):
// hand results as per-player nets, bonuses to a table, seating with the rejoin rule, partial
// cashouts, tournaments with a pool and chips, partial casino bets, zero wins, rollbacks, the casino
// bonus wallet v2, a withdrawal with a confirmed forfeiture, managed flushes, FX and openings.

#include "AccountDataValidator.hpp"
#include "BalanceAdjustedValidator.hpp"
#include "BalanceOpenedValidator.hpp"
#include "CasinoBetPlacedValidator.hpp"
#include "CasinoBonusActivatedValidator.hpp"
#include "CasinoBonusSettledValidator.hpp"
#include "CasinoBonusWinHeldValidator.hpp"
#include "CasinoDepositReleasedValidator.hpp"
#include "CasinoDepositReservedValidator.hpp"
#include "CasinoRolledBackValidator.hpp"
#include "CasinoWinPaidValidator.hpp"
#include "CurrencyConvertedValidator.hpp"
#include "HandPlayerValidator.hpp"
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
#include "WithdrawalExtrasValidator.hpp"
#include "WithdrawalPaidValidator.hpp"
#include "WithdrawalRequestedValidator.hpp"
#include "ledger/core/Amount.hpp"
#include "ledger/core/ProtocolTypes.hpp"
#include "ledger/core/StorageResultAccess.hpp"
#include "ledger/core/TextForPeople.hpp"
#include "ledger/templates/Accounts.hpp"
#include "ledger/templates/JournalEntries.hpp"
#include "ledger/templates/Links.hpp"
#include "ledger/templates/MoneyConfigs.hpp"
#include "ledger/templates/Transfers.hpp"
#include "ledger/templates/casino/BonusMoneyConfigs.hpp"
#include "ledger/templates/casino/CasinoTemplates.hpp"
#include "ledger/templates/casino/RollbackLegs.hpp"
#include "ledger/templates/chart/RakePoints.hpp"
#include "ledger/templates/chart/TemplateVersions.hpp"
#include "ledger/templates/other/OtherTemplates.hpp"
#include "ledger/templates/payments/PaymentsTemplates.hpp"
#include "ledger/templates/poker/PokerTemplates.hpp"
#include "ledger/templates/poker/SplitRakePoints.hpp"
#include "support/LedgerAnswers.hpp"
#include "support/MemoryLedger.hpp"
#include "support/RequestJson.hpp"
#include "support/RollbackTargets.hpp"
#include "support/TestAccess.hpp"
#include "support/TestMoney.hpp"
#include "support/TestValues.hpp"

#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <vector>

#include <gtest/gtest.h>

using namespace ledger;
using namespace ledger::templates;
using ledger::test::fundsJson;
using ledger::test::kEur;
using ledger::test::kUsd;
using ledger::test::MemoryLedger;
using ledger::test::moneyJson;
using ledger::test::strong;

namespace
{

constexpr std::uint64_t alice = 1, bob = 2, carol = 3;
const MoneyConfig kChips = moneyConfigOf(MoneyType::TournamentChips, Currency::TournamentChip);

Account inPlayAccount(const std::uint64_t p, const std::string& table = "t1", const MoneyConfig& moneyConfig = kEur) noexcept
{
  return playerInPlayAccount(strong<PlayerId>(p), moneyConfig, strong<RefId>(table));
}

// `p`'s buy-in reserved for waitlist entry `entry` (EUR).
Account waitlistAccount(const std::uint64_t p, const std::string& entry) noexcept
{
  return playerInWaitlistAccount(strong<PlayerId>(p), kEur, strong<RefId>(entry));
}

void expectPosted(const PostingOutcome& out) noexcept
{
  ASSERT_EQ(out.result(), PostingResult::Posted) << ledger_api::toStringStd(out.result()) << ": " << test::words(out);
}

// JSON of a request's parts: a quoted text and a number (Funds and MoneyConfig: fundsJson, moneyJson).
std::string q(const std::string& text) noexcept
{
  return "\"" + text + "\"";
}

std::string n(const std::uint64_t number) noexcept
{
  return std::to_string(number);
}

// A reason as a request carries it (the posting's reason, for the templates that take one).
std::string reason(const UpdateBalanceReason r) noexcept
{
  return n(ledger_api::toInt(r));
}

void seat(MemoryLedger& m, const std::uint64_t p, const Amount chips, const std::string& table = "t1") noexcept
{
  m.fund(p, chips);
  const auto request =
    test::request<PokerBoughtInValidator>(R"({"player_id":)" + n(p) + R"(,"idempotency_key":)" + q("buyin:" + table + ":" + n(p)) + R"(,"reason_id":)" +
                                          reason(UpdateBalanceReason::BuyIn) + R"(,"table_id":)" + q(table) + R"(,"funds":)" + fundsJson(kEur, chips) + "}");
  expectPosted(m.ledger.post(poker::boughtIn(request)));
}

bool isOpen(const MemoryLedger& m, const Account& account) noexcept
{
  const auto stored = m.account(account);
  return !stored || stored->status_id() == AccountStatus::Open;
}

// One player's part in a hand (HandPlayer).
std::string
handPlayer(const std::uint64_t p, const MoneyConfig& moneyConfig, const Amount net, const Amount participation = 0, const bool leftTable = false) noexcept
{
  return R"({"player_id":)" + n(p) + R"(,"net":)" + fundsJson(moneyConfig, net) + R"(,"participation":)" + std::to_string(participation) + R"(,"left_table":)" +
         (leftTable ? "true" : "false") + "}";
}

// A hand at `table` as the game server reports it: its rake, its players (handPlayer()) and its reason.
PokerHandNetsSettled handOf(const std::string& table,
                            const std::string& hand,
                            const MoneyConfig& moneyConfig,
                            const Amount rake,
                            const std::vector<std::string>& players,
                            const UpdateBalanceReason why = UpdateBalanceReason::WinLoss) noexcept
{
  std::string list;
  for (const auto& p : players)
  {
    list += (list.empty() ? "" : ",") + p;
  }
  return test::request<PokerHandNetsSettledValidator>(R"({"idempotency_key":)" + q("hand:" + table + ":" + hand) + R"(,"table_id":)" + q(table) +
                                                      R"(,"hand_id":)" + q(hand) + R"(,"rake":)" + fundsJson(moneyConfig, rake) + R"(,"players":[)" + list +
                                                      R"(],"reason_id":)" + reason(why) + "}");
}

// `p` reserves `amount` of available for waitlist entry `entry`.
PostingOutcome reserve(MemoryLedger& m, const std::uint64_t p, const std::string& entry, const Amount amount) noexcept
{
  return m.ledger.post(poker::waitlistReserved(test::request<PokerWaitlistReservedValidator>(R"({"player_id":)" + n(p) + R"(,"idempotency_key":)" +
                                                                                             q("reserve:" + entry) + R"(,"waitlist_entry_id":)" + q(entry) +
                                                                                             R"(,"funds":)" + fundsJson(kEur, amount) + "}")));
}

// `p` is seated at `table` from waitlist entry `entry` with `chips` (EUR).
PostingOutcome seatFrom(MemoryLedger& m, const std::uint64_t p, const std::string& entry, const std::string& table, const Amount chips) noexcept
{
  return m.ledger.post(poker::boughtIn(test::request<PokerBoughtInValidator>(
    R"({"player_id":)" + n(p) + R"(,"idempotency_key":)" + q("seat:" + entry) + R"(,"reason_id":)" + reason(UpdateBalanceReason::BuyIn) + R"(,"table_id":)" +
    q(table) + R"(,"funds":)" + fundsJson(kEur, chips) + R"(,"waitlist_entry_id":)" + q(entry) + "}")));
}

// `p` takes `chips` (EUR) off table t1.
PostingOutcome cashOut(MemoryLedger& m, const std::uint64_t p, const Amount chips, const std::string& key) noexcept
{
  return m.ledger.post(poker::cashedOut(test::request<PokerCashedOutValidator>(
    R"({"player_id":)" + n(p) + R"(,"idempotency_key":)" + q(key) + R"(,"reason_id":)" + reason(UpdateBalanceReason::Cashout) +
    R"(,"table_id":"t1","money_config":)" + moneyJson(kEur) + R"(,"funds":)" + fundsJson(kEur, chips) + "}")));
}

void expectClean(MemoryLedger& m) noexcept
{
  const auto report = m.reconcile();
  EXPECT_TRUE(report.violations().empty()) << test::describe(report);
}

} // namespace

// --- Poker ---------------------------------------------------------------------------------------

TEST(HandFromNets, LosersPayRakeToHouseAndChipsToWinners)
{
  MemoryLedger m;
  seat(m, alice, 100);
  seat(m, bob, 100);
  seat(m, carol, 100);
  const auto hand = handOf("t1",
                           "h1",
                           kEur,
                           3,
                           {handPlayer(alice, kEur, -50, 1'875'000), handPlayer(bob, kEur, -30, 1'125'000), handPlayer(carol, kEur, 77)},
                           UpdateBalanceReason::ShowdownWinLoss);
  const auto spec = poker::handNetsSettled(hand);
  ASSERT_TRUE(spec.ok()) << spec.error;
  expectPosted(m.ledger.post(*spec.value));
  EXPECT_EQ(m.balance(inPlayAccount(alice)), 50);
  EXPECT_EQ(m.balance(inPlayAccount(bob)), 70);
  EXPECT_EQ(m.balance(inPlayAccount(carol)), 177);
  EXPECT_EQ(m.ledger.post(*spec.value).result(), PostingResult::AlreadyPosted) << "one entry per hand";
  expectClean(m);
}

TEST(HandFromNets, FinalizationClosesTheTableAccountItEmpties)
{
  MemoryLedger m;
  seat(m, alice, 40);
  seat(m, bob, 100);
  const auto hand =
    handOf("t1", "h2", kEur, 2, {handPlayer(alice, kEur, -40, 1, true), handPlayer(bob, kEur, 38, 1, true)}, UpdateBalanceReason::ShowdownWinLossFinalization);
  const auto spec = poker::handNetsSettled(hand);
  ASSERT_TRUE(spec.ok()) << spec.error;
  expectPosted(m.ledger.post(*spec.value));
  EXPECT_FALSE(isOpen(m, inPlayAccount(alice))) << "emptied by the hand";
  EXPECT_TRUE(isOpen(m, inPlayAccount(bob))) << "a winner who left keeps the chips until cashed out";
  EXPECT_EQ(m.balance(inPlayAccount(bob)), 138);
}

TEST(HandFromNets, AShortStackWinnerNeverDipsBelowZero)
{
  MemoryLedger m;
  seat(m, alice, 1);
  seat(m, bob, 100);
  const auto hand = handOf("t1", "h3", kEur, 2, {handPlayer(alice, kEur, 48, 1), handPlayer(bob, kEur, -50, 1)}, UpdateBalanceReason::ShowdownWinLoss);
  const auto spec = poker::handNetsSettled(hand);
  ASSERT_TRUE(spec.ok()) << spec.error;
  expectPosted(m.ledger.post(*spec.value));
  EXPECT_EQ(m.balance(inPlayAccount(alice)), 49);
  expectClean(m);
}

TEST(HandFromNets, RefusesResultsThatDontBalance)
{
  const auto unbalanced = handOf("t1", "h", kEur, 0, {handPlayer(alice, kEur, -10), handPlayer(bob, kEur, 9)});
  EXPECT_FALSE(poker::handNetsSettled(unbalanced).ok());
  const auto twice = handOf("t1", "h", kEur, 0, {handPlayer(alice, kEur, -10), handPlayer(alice, kEur, 10)});
  EXPECT_FALSE(poker::handNetsSettled(twice).ok());
  const auto nobodyRaked = handOf("t1", "h", kEur, 1, {handPlayer(alice, kEur, -10), handPlayer(bob, kEur, 9)});
  EXPECT_FALSE(poker::handNetsSettled(nobodyRaked).ok()) << "rake needs participation to attribute it";
}

TEST(HandFromNets, ParticipationRakeIsBookedExactlyAsPoints)
{
  // The game server's participation rake is a double: 1 cent of rake shared by three equal
  // contributors is 0.333… each. Points keep it exact: 1,000,000 points, largest remainder.
  MemoryLedger m;
  seat(m, alice, 100);
  seat(m, bob, 100);
  seat(m, carol, 100);
  const Amount third = static_cast<Amount>(std::llround(1.0 / 3.0 * static_cast<double>(chart::kRakePointsPerMinor)));
  const auto hand    = handOf("t1",
                           "hp",
                           kEur,
                           1,
                              {handPlayer(alice, kEur, -10, third), handPlayer(bob, kEur, -10, third), handPlayer(carol, kEur, 19, third)},
                           UpdateBalanceReason::ShowdownWinLoss);
  const auto spec    = poker::handNetsSettled(hand);
  ASSERT_TRUE(spec.ok()) << spec.error;
  expectPosted(m.ledger.post(*spec.value));
  const auto rakePointsMoneyConfig = chart::rakePointsMoneyConfig(kEur);
  ASSERT_TRUE(rakePointsMoneyConfig.has_value());
  EXPECT_EQ(m.balance(playerRakePointsAccount(strong<PlayerId>(alice), *rakePointsMoneyConfig)), 333'334) << "the remainder goes to the earlier player";
  EXPECT_EQ(m.balance(playerRakePointsAccount(strong<PlayerId>(bob), *rakePointsMoneyConfig)), 333'333);
  EXPECT_EQ(m.balance(playerRakePointsAccount(strong<PlayerId>(carol), *rakePointsMoneyConfig)), 333'333);
  EXPECT_EQ(m.balance(inPlayAccount(carol)), 119);
  expectClean(m);

  // Over many hands the points add up to exactly the rake: a bonus paid from them rounds once.
  const auto weight = [](const std::uint64_t p, const Amount participation) noexcept
  {
    return test::request<HandPlayerValidator>(handPlayer(p, kEur, 0, participation));
  };
  EXPECT_EQ(poker::splitRakePoints(7, {weight(alice, 1), weight(bob, 1), weight(carol, 1)}), (std::vector<Amount>{2'333'334, 2'333'333, 2'333'333}));
  EXPECT_EQ(poker::splitRakePoints(0, {weight(alice, 5)}), (std::vector<Amount>{0}));
}

TEST(HandFromNets, ReconciliationCatchesRakeWithoutPoints)
{
  // I11: the points issued always equal house_rake x 10^6. A hand that books rake but no points
  // (here built by hand: the templates never do) is reported.
  MemoryLedger m;
  seat(m, alice, 100);
  const auto raw = test::must(templates::journalEntrySpec({
    .template_id      = JournalTemplate::PokerHandNetsSettled,
    .template_version = chart::version1(),
    .reason_id        = UpdateBalanceReason::ShowdownWinLoss,
    .idempotency_key  = test::strong<IdempotencyKey>("hand:t1:raw"),
    .transfers        = {templates::transfer(inPlayAccount(alice), houseRakeAccount(kEur, 0), strong<PositiveCents>(5))},
  }));
  expectPosted(m.ledger.post(raw));
  const auto report = m.reconcile();
  ASSERT_EQ(report.violations().size(), 1u) << test::describe(report);
  const auto* const violation = test::modelAt(report.violations(), 0);
  ASSERT_NE(violation, nullptr);
  EXPECT_EQ(violation->invariant().value(), "I11") << violation->message().value();
}

TEST(Seating, TheEntryPaysTheBuyInAndTheRestGoesBack)
{
  MemoryLedger m;
  m.fund(alice, 150);
  expectPosted(reserve(m, alice, "e1", 100));
  expectPosted(seatFrom(m, alice, "e1", "t1", 80));
  EXPECT_EQ(m.balance(inPlayAccount(alice)), 80);
  EXPECT_EQ(m.available(alice), 70);
  EXPECT_FALSE(isOpen(m, waitlistAccount(alice, "e1")));

  expectPosted(reserve(m, alice, "e2", 50));
  expectPosted(seatFrom(m, alice, "e2", "t2", 60));
  EXPECT_EQ(m.balance(inPlayAccount(alice, "t2")), 60);
  EXPECT_EQ(m.available(alice), 10);
}

TEST(Cashout, PartOfTheStackAndThenTheRestClosesTheTable)
{
  MemoryLedger m;
  seat(m, alice, 100);
  expectPosted(cashOut(m, alice, 30, "cashout:1"));
  EXPECT_EQ(m.balance(inPlayAccount(alice)), 70);
  EXPECT_TRUE(isOpen(m, inPlayAccount(alice)));
  expectPosted(cashOut(m, alice, 70, "cashout:2"));
  EXPECT_FALSE(isOpen(m, inPlayAccount(alice)));
  EXPECT_EQ(m.available(alice), 100);
}

TEST(TableBonuses, RakebackAndPromotionsCanGoToTheChips)
{
  MemoryLedger m;
  seat(m, alice, 100);
  expectPosted(m.ledger.post(poker::rakebackPaid(test::request<PokerRakebackPaidValidator>(
    R"({"player_id":)" + n(alice) + R"(,"idempotency_key":"rakeback:h1:1","funds":)" + fundsJson(kEur, 5) + R"(,"table_id":"t1"})"))));
  expectPosted(m.ledger.post(promo::credited(test::request<PromoCreditedValidator>(
    R"({"player_id":)" + n(alice) + R"(,"idempotency_key":"kick:h1:1","reason_id":)" + reason(UpdateBalanceReason::KickStarterBonus) +
    R"(,"campaign_id":"kickstarter","funds":)" + fundsJson(kEur, 7) + R"(,"table_id":"t1"})"))));
  EXPECT_EQ(m.balance(inPlayAccount(alice)), 112);
  EXPECT_EQ(m.available(alice), 0);
}

// --- Tournaments ---------------------------------------------------------------------------------

namespace
{

// `p` registers for `tournament` at session `session`: buy-in and fee in EUR, chips in kChips; from
// waitlist entry `entry` when given. The key is the one the template made before requests carried one.
TournamentBoughtIn registration(const std::uint64_t p,
                                const std::string& tournament,
                                const std::string& session,
                                const Amount buyIn,
                                const Amount fee,
                                const Amount chips,
                                const std::optional<std::string>& entry = std::nullopt) noexcept
{
  return test::request<TournamentBoughtInValidator>(
    R"({"player_id":)" + n(p) + R"(,"idempotency_key":)" + q("tournament:" + tournament + ":buy_in:" + n(p)) + R"(,"tournament_id":)" + q(tournament) +
    R"(,"session_id":)" + q(session) + (entry ? R"(,"waitlist_entry_id":)" + q(*entry) : std::string()) + R"(,"buy_in":)" + fundsJson(kEur, buyIn) +
    R"(,"fee":)" + fundsJson(kEur, fee) + R"(,"chips":)" + fundsJson(kChips, chips) + R"(,"reason_id":)" + reason(UpdateBalanceReason::BuyIn) + "}");
}

TournamentClosed closing(const std::string& tournament) noexcept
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
  expectPosted(m.ledger.post(tournament::boughtIn(registration(alice, "T1", "tt1", 100, 10, 1500, "e1"))));
  m.fund(bob, 110);
  expectPosted(m.ledger.post(tournament::boughtIn(registration(bob, "T1", "tt1", 100, 10, 1500))));
  const Account poolAccount = tournamentPoolAccount(strong<RefId>("T1"), kEur);
  EXPECT_EQ(m.balance(poolAccount), 200);
  EXPECT_EQ(m.balance(houseFeeIncomeAccount(kEur, 0)), 20);
  EXPECT_EQ(m.balance(inPlayAccount(alice, "tt1", kChips)), 1500);
  EXPECT_FALSE(isOpen(m, waitlistAccount(alice, "e1")));

  // A hand in chips: A busts and leaves.
  const auto hand =
    handOf("tt1", "th1", kChips, 0, {handPlayer(alice, kChips, -1500, 0, true), handPlayer(bob, kChips, 1500)}, UpdateBalanceReason::ShowdownWinLoss);
  const auto spec = poker::handNetsSettled(hand);
  ASSERT_TRUE(spec.ok()) << spec.error;
  expectPosted(m.ledger.post(*spec.value));
  EXPECT_FALSE(isOpen(m, inPlayAccount(alice, "tt1", kChips)));

  // B wins: chips burned, a prize above the pool (the house covers the overlay), the tournament closes.
  expectPosted(m.ledger.post(tournament::cashedOut(test::request<TournamentCashedOutValidator>(
    R"({"player_id":)" + n(bob) + R"(,"idempotency_key":"T1:burn:2","tournament_id":"T1","session_id":"tt1","money_config":)" + moneyJson(kChips) + "}"))));
  expectPosted(m.ledger.post(tournament::prizeAwarded(test::request<TournamentPrizeAwardedValidator>(
    R"({"player_id":)" + n(bob) + R"(,"tournament_id":"T1","prize_id":"1","funds":)" + fundsJson(kEur, 250) + "}"))));
  EXPECT_EQ(m.available(bob), 250);
  EXPECT_EQ(m.balance(houseOverlayExpenseAccount(kEur)), -50);
  // The prize emptied the pool: closing moves nothing, but closes the pool and the chip issuer.
  const auto closed = m.ledger.post(tournament::closed(closing("T1")));
  EXPECT_EQ(closed.result(), PostingResult::NothingToPost) << test::words(closed);
  EXPECT_EQ(closed.closed().size(), 2u);
  EXPECT_EQ(m.ledger.post(tournament::closed(closing("T1"))).result(), PostingResult::NothingToPost) << "repeatable";
  EXPECT_FALSE(isOpen(m, poolAccount));
  EXPECT_FALSE(isOpen(m, tournamentChipIssuerAccount(strong<RefId>("T1"), kChips)));
  expectClean(m);
}

TEST(Tournament, RefundReturnsBuyInAndFeeAndBurnsTheChips)
{
  MemoryLedger m;
  m.fund(carol, 55);
  expectPosted(m.ledger.post(tournament::boughtIn(registration(carol, "T2", "tt2", 50, 5, 1000))));
  const auto back = test::request<TournamentRefundedValidator>(
    R"({"player_id":)" + n(carol) + R"(,"idempotency_key":)" + q("tournament:T2:refund:" + n(carol)) + R"(,"tournament_id":"T2","session_id":"tt2","buy_in":)" +
    fundsJson(kEur, 50) + R"(,"fee":)" + fundsJson(kEur, 5) + R"(,"reason_id":)" + reason(UpdateBalanceReason::TournamentLogicErrorRestore) +
    R"(,"chip_config":)" + moneyJson(kChips) + "}");
  expectPosted(m.ledger.post(tournament::refunded(back)));
  EXPECT_EQ(m.available(carol), 55);
  EXPECT_FALSE(isOpen(m, inPlayAccount(carol, "tt2", kChips)));
  EXPECT_EQ(m.balance(tournamentChipIssuerAccount(strong<RefId>("T2"), kChips)), 0);
  expectClean(m);
}

TEST(Tournament, ClosingRefusesChipsStillInPlay)
{
  MemoryLedger m;
  m.fund(carol, 10);
  expectPosted(m.ledger.post(tournament::boughtIn(registration(carol, "T3", "tt3", 10, 0, 100))));
  EXPECT_EQ(m.ledger.post(tournament::closed(closing("T3"))).result(), PostingResult::PreconditionFailed);
}

// --- Casino --------------------------------------------------------------------------------------

namespace
{
const std::string kAgg = "slotegrator";

Account clearingAccount() noexcept
{
  return casinoAggregatorClearingAccount(strong<RefId>(kAgg), kEur);
}

// A casino round's fields (CasinoRound) for callback `tx` of round `roundId`, with the bonus that
// owns it, if any.
std::string roundJson(const std::uint64_t p,
                      const std::string& roundId,
                      const std::string& tx,
                      const UpdateBalanceReason why,
                      const std::optional<std::string>& bonus = std::nullopt) noexcept
{
  return R"({"player_id":)" + n(p) + R"(,"aggregator_id":)" + q(kAgg) + R"(,"round_id":)" + q(roundId) + R"(,"aggregator_tx_id":)" + q(tx) +
         (bonus ? R"(,"bonus_id":)" + q(*bonus) : std::string()) + R"(,"reason_id":)" + reason(why);
}

PostingOutcome bet(MemoryLedger& m,
                   const std::uint64_t p,
                   const std::string& roundId,
                   const std::string& tx,
                   const Amount stake,
                   const bool partial,
                   const std::optional<std::string>& bonus) noexcept
{
  const UpdateBalanceReason why = partial ? UpdateBalanceReason::CasinoWageringBet : UpdateBalanceReason::CasinoBet;
  return m.ledger.post(casino::betPlaced(test::request<CasinoBetPlacedValidator>(roundJson(p, roundId, tx, why, bonus) + R"(,"stake":)" +
                                                                                 fundsJson(kEur, stake) + (partial ? R"(,"partial":true})" : "}"))));
}

PostingOutcome win(MemoryLedger& m,
                   const std::uint64_t p,
                   const std::string& roundId,
                   const std::string& tx,
                   const Amount amount,
                   const std::optional<std::string>& bonus) noexcept
{
  return m.ledger.post(casino::winPaid(
    test::request<CasinoWinPaidValidator>(roundJson(p, roundId, tx, UpdateBalanceReason::CasinoWin, bonus) + R"(,"funds":)" + fundsJson(kEur, amount) + "}")));
}

PostingOutcome realBet(MemoryLedger& m, const std::uint64_t p, const std::string& tx, const Amount stake, const bool partial = false) noexcept
{
  return bet(m, p, "r-" + tx, tx, stake, partial, std::nullopt);
}

PostingOutcome realWin(MemoryLedger& m, const std::uint64_t p, const std::string& tx, const Amount amount) noexcept
{
  return win(m, p, "r-" + tx, tx, amount, std::nullopt);
}

// What a rollback of the callbacks `txs` acts on.
test::RollbackTargets targetsOf(MemoryLedger& m, const std::vector<std::string>& txs) noexcept
{
  const auto accountOf = [&m](const AccountId& id) noexcept -> std::optional<Account>
  {
    const auto stored      = m.storage->account(id);
    const auto* const data = ledger::valueOf(stored);
    return data && data->has_value() ? std::optional<Account>(AccountDataValidator::toAccount(**data)) : std::nullopt;
  };
  test::RollbackTargets out;
  for (const auto& tx : txs)
  {
    const auto entries = m.journalEntriesByLink(aggregatorTxLink(strong<RefId>(tx)));
    EXPECT_EQ(entries.size(), 1u);
    const auto* const entry = test::modelAt(entries, 0);
    if (!entry)
    {
      continue;
    }
    const auto legs = casino::legsOf(*entry, accountOf);
    out.legs.insert(out.legs.end(), legs.begin(), legs.end());
    out.entries.push_back(entry->id());
  }
  return out;
}

// Rolls back the callbacks `txs` (EUR) with callback `tx` of round `roundId`.
PostingOutcome rollBack(MemoryLedger& m,
                        const UpdateBalanceReason why,
                        const std::string& roundId,
                        const std::string& tx,
                        const std::vector<std::string>& txs,
                        const std::optional<std::string>& bonus = std::nullopt) noexcept
{
  std::string ids;
  for (const auto& t : txs)
  {
    ids += (ids.empty() ? "" : ",") + q(t);
  }
  const auto targets = targetsOf(m, txs);
  const auto request = test::request<CasinoRolledBackValidator>(roundJson(alice, roundId, tx, why, bonus) + R"(,"money_config":)" + moneyJson(kEur) +
                                                                R"(,"target_tx_ids":[)" + ids + "]}");
  return m.ledger.post(casino::rolledBack(request, targets.legs, targets.entries));
}
} // namespace

TEST(CasinoCompat, WageringBetTakesWhatTheRealWalletHolds)
{
  MemoryLedger m;
  m.fund(alice, 30);
  expectPosted(realBet(m, alice, "tx1", 100, true));
  EXPECT_EQ(m.available(alice), 0);
  EXPECT_EQ(m.balance(clearingAccount()), 30);
  EXPECT_EQ(realBet(m, alice, "tx2", 100, true).result(), PostingResult::PreconditionFailed) << "nothing left";
  EXPECT_EQ(realBet(m, alice, "tx3", 100).result(), PostingResult::InsufficientFunds) << "a plain bet is all or nothing";
}

TEST(CasinoCompat, AZeroWinIsAcceptedAndPostsNothing)
{
  MemoryLedger m;
  EXPECT_EQ(realWin(m, alice, "tx0", 0).result(), PostingResult::NothingToPost);
}

TEST(CasinoCompat, RollbackOfSpentWinningsLeavesADebt)
{
  MemoryLedger m;
  m.fund(alice, 100);
  expectPosted(realBet(m, alice, "b1", 100));
  expectPosted(realWin(m, alice, "w1", 500));
  expectPosted(m.ledger.post(p2p::transferred(test::request<P2pTransferredValidator>(
    R"({"from_player_id":)" + n(alice) + R"(,"to_player_id":)" + n(bob) + R"(,"funds":)" + fundsJson(kEur, 450) + R"(,"idempotency_key":"p2p:1"})"))));

  expectPosted(rollBack(m, UpdateBalanceReason::CasinoRollback, "r1", "rb1", {"b1", "w1"}));
  // The win (500) goes back, the stake (100) comes back: -400 for a player holding 50.
  EXPECT_EQ(m.available(alice), 0);
  EXPECT_EQ(m.balance(playerDebtAccount(strong<PlayerId>(alice), kEur)), -350);
  EXPECT_EQ(m.balance(clearingAccount()), 0);
  expectClean(m);
}

// --- Casino bonus wallet v2 ----------------------------------------------------------------------

namespace
{
const std::string kBonus   = "bonus-1";
const std::string kDeposit = test::uuid(1); // the qualifying deposit's transaction

Account principalAccount() noexcept
{
  return playerBonusDepositAccount(strong<PlayerId>(alice), kEur, strong<RefId>(kBonus));
}

Account heldAccount() noexcept
{
  return playerBonusWinningsAccount(strong<PlayerId>(alice), kEur, strong<RefId>(kBonus));
}

Account allowanceAccount() noexcept
{
  return bonusAllowanceAccount(strong<PlayerId>(alice), casino::allowanceMoneyConfig(kEur), strong<RefId>(kBonus));
}

Account forfeitAccount() noexcept
{
  return houseBonusForfeitAccount(kEur);
}

// Activates `bonus` of alice in `moneyConfig`, with its cash-out cap and qualifying deposit when given.
PostingOutcome activate(MemoryLedger& m,
                        const std::string& bonus,
                        const MoneyConfig& moneyConfig,
                        const std::optional<Amount>& cap,
                        const std::optional<std::string>& deposit = std::nullopt) noexcept
{
  return m.ledger.post(casino::bonusActivated(test::request<CasinoBonusActivatedValidator>(
    R"({"player_id":)" + n(alice) + R"(,"bonus_id":)" + q(bonus) + (deposit ? R"(,"deposit_id":)" + q(*deposit) : std::string()) + R"(,"money_config":)" +
    moneyJson(moneyConfig) + (cap ? R"(,"cashout_cap":)" + fundsJson(moneyConfig, *cap) : std::string()) + "}")));
}

void activateWithDeposit(MemoryLedger& m, const Amount deposit, const Amount cap) noexcept
{
  m.fund(alice, deposit);
  expectPosted(m.ledger.post(casino::depositReserved(test::request<CasinoDepositReservedValidator>(
    R"({"player_id":)" + n(alice) + R"(,"deposit_id":)" + q(kDeposit) + R"(,"funds":)" + fundsJson(kEur, deposit) + "}"))));
  expectPosted(activate(m, kBonus, kEur, cap, kDeposit));
}

PostingOutcome walletWin(MemoryLedger& m, const std::string& tx, const Amount amount) noexcept
{
  return win(m, alice, "r-" + tx, tx, amount, kBonus);
}

// The casino settles kBonus: `completed` or cancelled, with the bonus balance it settles (the
// template's reason: CasinoBonusCompleted or CasinoBonusForfeiture).
PostingOutcome settle(MemoryLedger& m, const std::string& settlementId, const Amount bonusBalance, const bool completed) noexcept
{
  return m.ledger.post(casino::bonusSettled(test::request<CasinoBonusSettledValidator>(
    R"({"player_id":)" + n(alice) + R"(,"bonus_id":)" + q(kBonus) + R"(,"campaign_id":"welcome","settlement_id":)" + q(settlementId) + R"(,"bonus_balance":)" +
    fundsJson(kEur, bonusBalance) + R"(,"completed":)" + (completed ? "true" : "false") + "}")));
}
} // namespace

TEST(Wallet, DepositReservationBecomesThePrincipal)
{
  MemoryLedger m;
  activateWithDeposit(m, 1000, 5000);
  EXPECT_EQ(m.available(alice), 0);
  EXPECT_EQ(m.balance(principalAccount()), 1000);
  EXPECT_EQ(m.balance(allowanceAccount()), 5000);
  EXPECT_EQ(m.ledger
              .post(casino::depositReleased(test::request<CasinoDepositReleasedValidator>(R"({"player_id":)" + n(alice) + R"(,"money_config":)" +
                                                                                          moneyJson(kEur) + R"(,"deposit_id":)" + q(kDeposit) + "}")))
              .result(),
            PostingResult::PreconditionFailed)
    << "a bonus took it";
}

TEST(Wallet, OneLiveBonusPerPlayerAndCurrency)
{
  MemoryLedger m;
  activateWithDeposit(m, 100, 500);
  EXPECT_EQ(activate(m, "bonus-2", kEur, 500).result(), PostingResult::PreconditionFailed) << "the EUR slot is taken";
  expectPosted(activate(m, "bonus-usd", kUsd, 500));
}

TEST(Wallet, StakesSpendPrincipalThenFreeMoneyThenHeldWinnings)
{
  MemoryLedger m;
  activateWithDeposit(m, 1000, 5000);
  m.fund(alice, 500);
  expectPosted(walletWin(m, "w1", 300));
  EXPECT_EQ(m.balance(heldAccount()), 300);
  expectPosted(bet(m, alice, "r", "s1", 1700, false, kBonus));
  EXPECT_EQ(m.balance(principalAccount()), 0);
  EXPECT_EQ(m.available(alice), 0);
  EXPECT_EQ(m.balance(heldAccount()), 100);

  expectPosted(bet(m, alice, "r", "s2", 1000, true, kBonus));
  EXPECT_EQ(m.balance(heldAccount()), 0) << "the casino covers the rest from the bonus balance";

  // Rolling the first stake back while the bonus is live puts every part back where it was.
  expectPosted(rollBack(m, UpdateBalanceReason::CasinoRefund, "r", "rb", {"s1"}, kBonus));
  EXPECT_EQ(m.balance(principalAccount()), 1000);
  EXPECT_EQ(m.available(alice), 500);
  EXPECT_EQ(m.balance(heldAccount()), 200);
  expectClean(m);
}

TEST(Wallet, CompletionReleasesWithinTheCapAndUnlocksThePrincipal)
{
  // The policy's worked example: D 1000, held 2500, bonus 4000, cap 5000 → 2500 + 2500 released,
  // 1500 of bonus money forfeited (it is the casino's), 6000 available.
  MemoryLedger m;
  activateWithDeposit(m, 1000, 5000);
  expectPosted(walletWin(m, "w1", 2500));
  expectPosted(settle(m, kBonus, 4000, true));
  EXPECT_EQ(m.available(alice), 6000);
  EXPECT_EQ(m.balance(houseBonusExpenseAccount(kEur, strong<RefId>("welcome"))), -2500);
  EXPECT_EQ(m.balance(allowanceAccount()), 0);
  EXPECT_FALSE(isOpen(m, heldAccount()));
  EXPECT_FALSE(isOpen(m, principalAccount()));

  // A late win after completion: nothing left of the allowance, so it is forfeited.
  expectPosted(walletWin(m, "w2", 100));
  EXPECT_EQ(m.balance(forfeitAccount()), 100);
  // A late settle pays nothing either.
  EXPECT_EQ(settle(m, "late-1", 50, true).result(), PostingResult::NothingToPost);
  expectClean(m);
}

TEST(Wallet, CancellationForfeitsHeldWinningsAndFreesTheSlot)
{
  MemoryLedger m;
  activateWithDeposit(m, 1000, 5000);
  expectPosted(walletWin(m, "w1", 300));
  expectPosted(settle(m, "wallet-cancel", 0, false));
  EXPECT_EQ(m.available(alice), 1000);
  EXPECT_EQ(m.balance(forfeitAccount()), 300);
  EXPECT_FALSE(isOpen(m, allowanceAccount()));

  // A win after the cancel is forfeited; rolling it back takes it from the forfeit.
  expectPosted(walletWin(m, "w2", 40));
  expectPosted(rollBack(m, UpdateBalanceReason::CasinoRollback, "r", "rb", {"w2"}, kBonus));
  EXPECT_EQ(m.balance(forfeitAccount()), 300);
  EXPECT_EQ(m.available(alice), 1000);

  expectPosted(activate(m, "bonus-2", kEur, std::nullopt));
  expectClean(m);
}

TEST(Wallet, PokerWinningsAreHeldWhileTheBonusIsLive)
{
  MemoryLedger m;
  activateWithDeposit(m, 100, 500);
  m.fund(alice, 70);
  expectPosted(m.ledger.post(casino::bonusWinHeld(test::request<CasinoBonusWinHeldValidator>(
    R"({"player_id":)" + n(alice) + R"(,"idempotency_key":"poker/t1/h1/24","reason_id":)" + reason(UpdateBalanceReason::ShowdownWinLoss) + R"(,"bonus_id":)" +
    q(kBonus) + R"(,"funds":)" + fundsJson(kEur, 70) + "}"))));
  EXPECT_EQ(m.balance(heldAccount()), 70);
  EXPECT_EQ(m.available(alice), 0);
}

// --- Payments, managed players, FX, openings -----------------------------------------------------

namespace
{
// A payment's fields (Payment) for `p` through Skrill (1, its clearing account "Skrill"): EUR
// `amount` of transaction `transactionId`, then `more` (",\"field\":…").
std::string skrillPayment(const std::uint64_t p, const Amount amount, const std::string& transactionId, const std::string& more = {}) noexcept
{
  return R"({"player_id":)" + n(p) + R"(,"funds":)" + fundsJson(kEur, amount) + R"(,"provider":1,"transaction_id":)" + q(transactionId) + more + "}";
}

PostingOutcome
withdrawalRequest(MemoryLedger& m, const std::uint64_t p, const Amount amount, const std::string& transactionId, const std::string& more = {}) noexcept
{
  return m.ledger.post(withdrawal::requested(test::request<WithdrawalRequestedValidator>(skrillPayment(p, amount, transactionId, more))));
}
} // namespace

TEST(PaymentsCompat, WithdrawalWithAConfirmedForfeiture)
{
  MemoryLedger m;
  m.fund(alice, 100);
  expectPosted(withdrawalRequest(m, alice, 60, test::uuid(11), R"(,"bonus_forfeiture":)" + fundsJson(kEur, 10)));
  EXPECT_EQ(m.available(alice), 30);
  EXPECT_EQ(m.balance(playerPendingWithdrawalAccount(strong<PlayerId>(alice), kEur)), 60);
  EXPECT_EQ(m.balance(houseBonusForfeitAccount(kEur)), 10);
}

TEST(ManagedCompat, FlushTakesEverythingUnderTheLock)
{
  MemoryLedger m;
  const auto flush = [&m](const std::string& key) noexcept
  {
    return m.ledger.post(managed::flushed(test::request<ManagedFlushedValidator>(R"({"player_id":)" + n(alice) + R"(,"idempotency_key":)" + q(key) +
                                                                                 R"(,"money_config":)" + moneyJson(kEur) + "}")));
  };
  expectPosted(m.ledger.post(managed::toppedUp(
    test::request<ManagedToppedUpValidator>(R"({"player_id":)" + n(alice) + R"(,"idempotency_key":"top-up:1","funds":)" + fundsJson(kEur, 70) + "}"))));
  expectPosted(flush("flush:1"));
  EXPECT_EQ(m.available(alice), 0);
  EXPECT_EQ(flush("flush:2").result(), PostingResult::NothingToPost);
}

TEST(FxCompat, ConversionBooksBothHalves)
{
  MemoryLedger m;
  m.fund(alice, 100);
  expectPosted(m.ledger.post(
    currency::converted(test::request<CurrencyConvertedValidator>(R"({"player_id":)" + n(alice) + R"(,"idempotency_key":"fx:1","from":)" +
                                                                  fundsJson(kEur, 100) + R"(,"to":)" + fundsJson(kUsd, 110) + R"(,"rate":"1.1"})"))));
  EXPECT_EQ(m.available(alice, kEur), 0);
  EXPECT_EQ(m.available(alice, kUsd), 110);
  expectClean(m);
}

TEST(OpeningsCompat, AStartingGrantAndAPresavedBalanceOnTheSameAccount)
{
  MemoryLedger m;
  const auto opening = [&m](const UpdateBalanceReason why, const Amount amount, const std::string& key) noexcept
  {
    return m.ledger.post(
      balance::opened(test::request<BalanceOpenedValidator>(R"({"player_id":)" + n(alice) + R"(,"idempotency_key":)" + q(key) + R"(,"reason_id":)" +
                                                            reason(why) + R"(,"funds":)" + fundsJson(test::kPlay, amount) + "}")));
  };
  expectPosted(opening(UpdateBalanceReason::Initial, 1000, "initial:1"));
  expectPosted(opening(UpdateBalanceReason::PresavedBalance, 250, "presaved:1"));
  EXPECT_EQ(m.available(alice, test::kPlay), 1250);
}

// --- Withdrawal revision (HANDOVER D-R4) ---------------------------------------------------------

TEST(WithdrawalRevision, IsTheLatestWithdrawalRequestEntry)
{
  MemoryLedger m;
  m.fund(alice, 1000);
  EXPECT_EQ(m.latestJournalEntryOf(alice, AccountType::PlayerPendingWithdrawal, JournalTemplate::WithdrawalRequested), std::nullopt);
  const auto one = withdrawalRequest(m, alice, 100, test::uuid(21));
  expectPosted(one);
  EXPECT_EQ(m.latestJournalEntryOf(alice, AccountType::PlayerPendingWithdrawal, JournalTemplate::WithdrawalRequested), one.journal_entry_id());
  const auto two = withdrawalRequest(m, alice, 50, test::uuid(22));
  expectPosted(two);
  EXPECT_EQ(m.latestJournalEntryOf(alice, AccountType::PlayerPendingWithdrawal, JournalTemplate::WithdrawalRequested), two.journal_entry_id());
  EXPECT_EQ(m.latestJournalEntryOf(bob, AccountType::PlayerPendingWithdrawal, JournalTemplate::WithdrawalRequested), std::nullopt);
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
              .post(balance::adjusted(test::request<BalanceAdjustedValidator>(R"({"player_id":)" + n(alice) + R"(,"idempotency_key":"adj-min","reason_id":)" +
                                                                              reason(UpdateBalanceReason::ManualBalanceEdit) + R"(,"funds":)" +
                                                                              fundsJson(kEur, kMin) + R"(,"actor":"admin:7","comment":"support ticket 42"})")))
              .result(),
            PostingResult::Invalid)
    << "-INT64_MIN has no value";

  const auto taxed = test::make<WithdrawalExtrasValidator>({
    .tax         = test::funds(kEur, kMax),
    .tax_country = test::strong<ledger_api::CountryCode>("BR"),
  });
  EXPECT_EQ(m.ledger
              .post(withdrawal::paid(
                test::request<WithdrawalPaidValidator>(skrillPayment(alice, 100, test::uuid(31), R"(,"fee_to_house":)" + fundsJson(kEur, kMax))), taxed))
              .result(),
            PostingResult::Invalid)
    << "fee + tax would overflow";

  const auto nets = handOf("t9", "h9", kEur, 0, {handPlayer(alice, kEur, kMax, 1), handPlayer(bob, kEur, kMax, 1), handPlayer(carol, kEur, kMin, 1)});
  EXPECT_EQ(m.ledger.post(poker::handNetsSettled(nets)).result(), PostingResult::Invalid) << "the nets' sum overflows";

  const Amount rake = kMax / 1'000'000 + 1;
  const auto raked  = handOf("t9", "h10", kEur, rake, {handPlayer(alice, kEur, -rake, 1), handPlayer(bob, kEur, 0, 1)});
  EXPECT_EQ(m.ledger.post(poker::handNetsSettled(raked)).result(), PostingResult::Invalid) << "rake x 10^6 overflows";
  expectClean(m);
}
