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
#include "CasinoRoundValidator.hpp"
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
#include "WithdrawalPaidValidator.hpp"
#include "WithdrawalRequestedValidator.hpp"
#include "logic/core/AsCents.hpp"
#include "logic/core/ProtocolTypes.hpp"
#include "logic/core/TextForPeople.hpp"
#include "logic/operations/Accounts.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/Links.hpp"
#include "logic/operations/MoneyConfigs.hpp"
#include "logic/operations/Shards.hpp"
#include "logic/operations/Transfers.hpp"
#include "logic/operations/casino/BonusMoneyConfigs.hpp"
#include "logic/operations/casino/CasinoOperations.hpp"
#include "logic/operations/casino/CasinoRounds.hpp"
#include "logic/operations/casino/RollbackLegs.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "logic/operations/chart/RakePoints.hpp"
#include "logic/operations/chart/ShardCount.hpp"
#include "logic/operations/other/OtherOperations.hpp"
#include "logic/operations/payments/PaymentsOperations.hpp"
#include "logic/operations/poker/PokerOperations.hpp"
#include "logic/operations/poker/SplitRakePoints.hpp"
#include "service/LedgerService.hpp"
#include "support/LedgerAnswers.hpp"
#include "support/MemoryLedger.hpp"
#include "support/RequestJson.hpp"
#include "support/RollbackTargets.hpp"
#include "support/TestAccess.hpp"
#include "support/TestAccounts.hpp"
#include "support/TestMoney.hpp"
#include "support/TestValues.hpp"

#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <gtest/gtest.h>

using namespace ledger;
using namespace ledger::operations;
using ledger::test::fundsJson;
using ledger::test::kEur;
using ledger::test::kUsd;
using ledger::test::MemoryLedger;
using ledger::test::moneyJson;
using ledger::test::strong;

namespace
{

constexpr std::uint64_t alice = 1, bob = 2, carol = 3;
const MoneyConfig kChips = getMoneyConfig(MoneyType::TournamentChips, Currency::TournamentChip);

Account inPlayAccount(const std::uint64_t player, const std::string& table = "t1", const MoneyConfig& moneyConfig = kEur) noexcept
{
  return getPlayerInPlayAccount(strong<PlayerId>(player), moneyConfig, strong<ExternalRefId>(table));
}

// `player`'s buy-in reserved for waitlist entry `entry` (EUR).
Account waitlistAccount(const std::uint64_t player, const std::string& entry) noexcept
{
  return getPlayerInWaitlistAccount(strong<PlayerId>(player), kEur, strong<ExternalRefId>(entry));
}

void expectPosted(const PostingOutcome& outcome) noexcept
{
  ASSERT_EQ(outcome.result(), PostingResult::Posted) << ledger_api::toStringStd(outcome.result()) << ": " << test::refusalWords(outcome);
}

// JSON of a request's parts: a quoted text and a number (Funds and MoneyConfig: fundsJson, moneyJson).
std::string quoted(const std::string& text) noexcept
{
  return "\"" + text + "\"";
}

std::string getNumber(const std::uint64_t value) noexcept
{
  return std::to_string(value);
}

// A reason as a request carries it (the posting's reason, for the operations that take one).
std::string reasonNumber(const UpdateBalanceReason reason) noexcept
{
  return getNumber(ledger_api::toInt(reason));
}

void seat(MemoryLedger& memoryLedger, const std::uint64_t player, const std::int64_t chips, const std::string& table = "t1") noexcept
{
  memoryLedger.fund(player, chips);

  const PokerBoughtIn request = test::request<PokerBoughtInValidator>(
    R"({"player_id":)" + getNumber(player) + R"(,"idempotency_key":)" + quoted("buyin:" + table + ":" + getNumber(player)) + R"(,"reason_id":)" +
    reasonNumber(UpdateBalanceReason::BuyIn) + R"(,"table_id":)" + quoted(table) + R"(,"funds":)" + fundsJson(kEur, chips) + "}");

  expectPosted(memoryLedger.ledger.post(LedgerService::planPokerBoughtIn(request)));
}

bool isOpen(const MemoryLedger& memoryLedger, const Account& account) noexcept
{
  const std::optional<AccountData> stored = memoryLedger.getAccount(account);
  return !stored || stored->status_id() == AccountStatus::Open;
}

// One player's part in a hand (HandPlayer).
std::string handPlayer(const std::uint64_t player,
                       const MoneyConfig& moneyConfig,
                       const std::int64_t net,
                       const std::int64_t participation = 0,
                       const bool leftTable             = false) noexcept
{
  return R"({"player_id":)" + getNumber(player) + R"(,"net":)" + fundsJson(moneyConfig, net) + R"(,"participation":)" + std::to_string(participation) +
         R"(,"left_table":)" + (leftTable ? "true" : "false") + "}";
}

// A hand at `table` as the game server reports it: its rake, its players (handPlayer()) and its reason.
PokerHandNetsSettled handOf(const std::string& table,
                            const std::string& hand,
                            const MoneyConfig& moneyConfig,
                            const std::int64_t rake,
                            const std::vector<std::string>& players,
                            const UpdateBalanceReason why = UpdateBalanceReason::WinLoss) noexcept
{
  std::string list;
  for (const std::string& player : players)
  {
    list += (list.empty() ? "" : ",") + player;
  }

  return test::request<PokerHandNetsSettledValidator>(R"({"idempotency_key":)" + quoted("hand:" + table + ":" + hand) + R"(,"table_id":)" + quoted(table) +
                                                      R"(,"hand_id":)" + quoted(hand) + R"(,"rake":)" + fundsJson(moneyConfig, rake) + R"(,"players":[)" +
                                                      list + R"(],"reason_id":)" + reasonNumber(why) + "}");
}

// `player` reserves `amount` of available for waitlist entry `entry`.
PostingOutcome reserve(MemoryLedger& memoryLedger, const std::uint64_t player, const std::string& entry, const std::int64_t amount) noexcept
{
  return memoryLedger.ledger.post(LedgerService::planPokerWaitlistReserved(
    test::request<PokerWaitlistReservedValidator>(R"({"player_id":)" + getNumber(player) + R"(,"idempotency_key":)" + quoted("reserve:" + entry) +
                                                  R"(,"waitlist_entry_id":)" + quoted(entry) + R"(,"funds":)" + fundsJson(kEur, amount) + "}")));
}

// `player` is seated at `table` from waitlist entry `entry` with `chips` (EUR).
PostingOutcome
seatFrom(MemoryLedger& memoryLedger, const std::uint64_t player, const std::string& entry, const std::string& table, const std::int64_t chips) noexcept
{
  return memoryLedger.ledger.post(LedgerService::planPokerBoughtIn(
    test::request<PokerBoughtInValidator>(R"({"player_id":)" + getNumber(player) + R"(,"idempotency_key":)" + quoted("seat:" + entry) + R"(,"reason_id":)" +
                                          reasonNumber(UpdateBalanceReason::BuyIn) + R"(,"table_id":)" + quoted(table) + R"(,"funds":)" +
                                          fundsJson(kEur, chips) + R"(,"waitlist_entry_id":)" + quoted(entry) + "}")));
}

// `player` takes `chips` (EUR) off table t1.
PostingOutcome cashOut(MemoryLedger& memoryLedger, const std::uint64_t player, const std::int64_t chips, const std::string& key) noexcept
{
  return memoryLedger.ledger.post(LedgerService::planPokerCashedOut(test::request<PokerCashedOutValidator>(
    R"({"player_id":)" + getNumber(player) + R"(,"idempotency_key":)" + quoted(key) + R"(,"reason_id":)" + reasonNumber(UpdateBalanceReason::Cashout) +
    R"(,"table_id":"t1","money_config":)" + moneyJson(kEur) + R"(,"funds":)" + fundsJson(kEur, chips) + "}")));
}

void expectClean(MemoryLedger& memoryLedger) noexcept
{
  const ReconcileReport report = memoryLedger.reconcile();
  EXPECT_TRUE(report.violations().empty()) << test::findingsText(report);
}

} // namespace

// --- Poker ---------------------------------------------------------------------------------------

TEST(HandFromNets, LosersPayRakeToHouseAndChipsToWinners)
{
  MemoryLedger memoryLedger;
  seat(memoryLedger, alice, 100);
  seat(memoryLedger, bob, 100);
  seat(memoryLedger, carol, 100);

  const PokerHandNetsSettled hand = handOf("t1",
                                           "h1",
                                           kEur,
                                           3,
                                           {handPlayer(alice, kEur, -50, 1'875'000), handPlayer(bob, kEur, -30, 1'125'000), handPlayer(carol, kEur, 77)},
                                           UpdateBalanceReason::ShowdownWinLoss);

  const Result<JournalEntrySpec> spec = LedgerService::planPokerHandNetsSettled(hand);
  ASSERT_TRUE(spec.ok()) << spec.error;
  expectPosted(memoryLedger.ledger.post(*spec.value));
  EXPECT_EQ(memoryLedger.getBalance(inPlayAccount(alice)), 50);
  EXPECT_EQ(memoryLedger.getBalance(inPlayAccount(bob)), 70);
  EXPECT_EQ(memoryLedger.getBalance(inPlayAccount(carol)), 177);
  EXPECT_EQ(memoryLedger.ledger.post(*spec.value).result(), PostingResult::AlreadyPosted) << "one entry per hand";
  expectClean(memoryLedger);
}

TEST(HandFromNets, FinalizationClosesTheTableAccountItEmpties)
{
  MemoryLedger memoryLedger;
  seat(memoryLedger, alice, 40);
  seat(memoryLedger, bob, 100);

  const PokerHandNetsSettled hand =
    handOf("t1", "h2", kEur, 2, {handPlayer(alice, kEur, -40, 1, true), handPlayer(bob, kEur, 38, 1, true)}, UpdateBalanceReason::ShowdownWinLossFinalization);

  const Result<JournalEntrySpec> spec = LedgerService::planPokerHandNetsSettled(hand);
  ASSERT_TRUE(spec.ok()) << spec.error;
  expectPosted(memoryLedger.ledger.post(*spec.value));
  EXPECT_FALSE(isOpen(memoryLedger, inPlayAccount(alice))) << "emptied by the hand";
  EXPECT_TRUE(isOpen(memoryLedger, inPlayAccount(bob))) << "a winner who left keeps the chips until cashed out";
  EXPECT_EQ(memoryLedger.getBalance(inPlayAccount(bob)), 138);
}

TEST(HandFromNets, AShortStackWinnerNeverDipsBelowZero)
{
  MemoryLedger memoryLedger;
  seat(memoryLedger, alice, 1);
  seat(memoryLedger, bob, 100);

  const PokerHandNetsSettled hand =
    handOf("t1", "h3", kEur, 2, {handPlayer(alice, kEur, 48, 1), handPlayer(bob, kEur, -50, 1)}, UpdateBalanceReason::ShowdownWinLoss);

  const Result<JournalEntrySpec> spec = LedgerService::planPokerHandNetsSettled(hand);
  ASSERT_TRUE(spec.ok()) << spec.error;
  expectPosted(memoryLedger.ledger.post(*spec.value));
  EXPECT_EQ(memoryLedger.getBalance(inPlayAccount(alice)), 49);
  expectClean(memoryLedger);
}

TEST(HandFromNets, RefusesResultsThatDontBalance)
{
  const PokerHandNetsSettled unbalanced = handOf("t1", "h", kEur, 0, {handPlayer(alice, kEur, -10), handPlayer(bob, kEur, 9)});
  EXPECT_FALSE(LedgerService::planPokerHandNetsSettled(unbalanced).ok());
  const PokerHandNetsSettled twice = handOf("t1", "h", kEur, 0, {handPlayer(alice, kEur, -10), handPlayer(alice, kEur, 10)});
  EXPECT_FALSE(LedgerService::planPokerHandNetsSettled(twice).ok());
  const PokerHandNetsSettled nobodyRaked = handOf("t1", "h", kEur, 1, {handPlayer(alice, kEur, -10), handPlayer(bob, kEur, 9)});
  EXPECT_FALSE(LedgerService::planPokerHandNetsSettled(nobodyRaked).ok()) << "rake needs participation to attribute it";
}

TEST(HandFromNets, ParticipationRakeIsBookedExactlyAsPoints)
{
  // The game server's participation rake is a double: 1 cent of rake shared by three equal
  // contributors is 0.333… each. Points keep it exact: 1,000,000 points, largest remainder.
  MemoryLedger memoryLedger;
  seat(memoryLedger, alice, 100);
  seat(memoryLedger, bob, 100);
  seat(memoryLedger, carol, 100);
  const std::int64_t third = static_cast<std::int64_t>(std::llround(1.0 / 3.0 * static_cast<double>(chart::kRakePointsPerMinor)));

  const PokerHandNetsSettled hand = handOf("t1",
                                           "hp",
                                           kEur,
                                           1,
                                           {handPlayer(alice, kEur, -10, third), handPlayer(bob, kEur, -10, third), handPlayer(carol, kEur, 19, third)},
                                           UpdateBalanceReason::ShowdownWinLoss);

  const Result<JournalEntrySpec> spec = LedgerService::planPokerHandNetsSettled(hand);
  ASSERT_TRUE(spec.ok()) << spec.error;
  expectPosted(memoryLedger.ledger.post(*spec.value));
  const std::optional<MoneyConfig> rakePointsMoneyConfig = chart::getRakePointsMoneyConfig(kEur);
  ASSERT_TRUE(rakePointsMoneyConfig.has_value());
  EXPECT_EQ(memoryLedger.getBalance(getPlayerRakePointsAccount(strong<PlayerId>(alice), *rakePointsMoneyConfig)), 333'334)
    << "the remainder goes to the earlier player";
  EXPECT_EQ(memoryLedger.getBalance(getPlayerRakePointsAccount(strong<PlayerId>(bob), *rakePointsMoneyConfig)), 333'333);
  EXPECT_EQ(memoryLedger.getBalance(getPlayerRakePointsAccount(strong<PlayerId>(carol), *rakePointsMoneyConfig)), 333'333);
  EXPECT_EQ(memoryLedger.getBalance(inPlayAccount(carol)), 119);
  expectClean(memoryLedger);

  // Over many hands the points add up to exactly the rake: a bonus paid from them rounds once.
  const auto weight = [](const std::uint64_t player, const std::int64_t participation) noexcept
  {
    return test::request<HandPlayerValidator>(handPlayer(player, kEur, 0, participation));
  };

  EXPECT_EQ(poker::splitRakePoints(asCents(7), {weight(alice, 1), weight(bob, 1), weight(carol, 1)}),
            (std::vector<Cents>{asCents(2'333'334), asCents(2'333'333), asCents(2'333'333)}));
  EXPECT_EQ(poker::splitRakePoints(asCents(0), {weight(alice, 5)}), (std::vector<Cents>{asCents(0)}));
}

TEST(HandFromNets, ReconciliationCatchesRakeWithoutPoints)
{
  // I11: the points issued always equal house_rake x 10^6. A hand that books rake but no points
  // (here built by hand: the operations never do) is reported.
  MemoryLedger memoryLedger;
  seat(memoryLedger, alice, 100);

  const JournalEntrySpec raw = test::must(operations::getJournalEntrySpec({
    .operation_id      = LedgerOperation::PokerHandNetsSettled,
    .operation_version = chart::version1(),
    .reason_id         = UpdateBalanceReason::ShowdownWinLoss,
    .idempotency_key   = test::strong<IdempotencyKey>("hand:t1:raw"),
    .transfers         = {operations::transfer(inPlayAccount(alice), getHouseRakeAccount(kEur, strong<ExternalRefId>("hand-1")), strong<PositiveCents>(5))},
  }));

  expectPosted(memoryLedger.ledger.post(raw));
  const ReconcileReport report = memoryLedger.reconcile();
  ASSERT_EQ(report.violations().size(), 1u) << test::findingsText(report);
  const Violation* const violation = test::modelAt(report.violations(), 0);
  ASSERT_NE(violation, nullptr);
  EXPECT_EQ(violation->invariant().value(), "I11") << violation->message().value();
}

TEST(Seating, TheEntryPaysTheBuyInAndTheRestGoesBack)
{
  MemoryLedger memoryLedger;
  memoryLedger.fund(alice, 150);
  expectPosted(reserve(memoryLedger, alice, "e1", 100));
  expectPosted(seatFrom(memoryLedger, alice, "e1", "t1", 80));
  EXPECT_EQ(memoryLedger.getBalance(inPlayAccount(alice)), 80);
  EXPECT_EQ(memoryLedger.available(alice), 70);
  EXPECT_FALSE(isOpen(memoryLedger, waitlistAccount(alice, "e1")));

  expectPosted(reserve(memoryLedger, alice, "e2", 50));
  expectPosted(seatFrom(memoryLedger, alice, "e2", "t2", 60));
  EXPECT_EQ(memoryLedger.getBalance(inPlayAccount(alice, "t2")), 60);
  EXPECT_EQ(memoryLedger.available(alice), 10);
}

TEST(Cashout, PartOfTheStackAndThenTheRestClosesTheTable)
{
  MemoryLedger memoryLedger;
  seat(memoryLedger, alice, 100);
  expectPosted(cashOut(memoryLedger, alice, 30, "cashout:1"));
  EXPECT_EQ(memoryLedger.getBalance(inPlayAccount(alice)), 70);
  EXPECT_TRUE(isOpen(memoryLedger, inPlayAccount(alice)));
  expectPosted(cashOut(memoryLedger, alice, 70, "cashout:2"));
  EXPECT_FALSE(isOpen(memoryLedger, inPlayAccount(alice)));
  EXPECT_EQ(memoryLedger.available(alice), 100);
}

TEST(TableBonuses, RakebackAndPromotionsCanGoToTheChips)
{
  MemoryLedger memoryLedger;
  seat(memoryLedger, alice, 100);
  expectPosted(memoryLedger.ledger.post(LedgerService::planPokerRakebackPaid(test::request<PokerRakebackPaidValidator>(
    R"({"player_id":)" + getNumber(alice) + R"(,"idempotency_key":"rakeback:h1:1","funds":)" + fundsJson(kEur, 5) + R"(,"table_id":"t1"})"))));
  expectPosted(memoryLedger.ledger.post(LedgerService::planPromoCredited(test::request<PromoCreditedValidator>(
    R"({"player_id":)" + getNumber(alice) + R"(,"idempotency_key":"kick:h1:1","reason_id":)" + reasonNumber(UpdateBalanceReason::KickStarterBonus) +
    R"(,"campaign_id":"kickstarter","funds":)" + fundsJson(kEur, 7) + R"(,"table_id":"t1"})"))));
  EXPECT_EQ(memoryLedger.getBalance(inPlayAccount(alice)), 112);
  EXPECT_EQ(memoryLedger.available(alice), 0);
}

// --- Tournaments ---------------------------------------------------------------------------------

namespace
{

// `player` registers for `tournament` at session `session`: buy-in and fee in EUR, chips in kChips; from
// waitlist entry `entry` when given; keyed "tournament:<tournament>:buy_in:<player>".
TournamentBoughtIn registration(const std::uint64_t player,
                                const std::string& tournament,
                                const std::string& session,
                                const std::int64_t buyIn,
                                const std::int64_t fee,
                                const std::int64_t chips,
                                const std::optional<std::string>& entry = std::nullopt) noexcept
{
  return test::request<TournamentBoughtInValidator>(
    R"({"player_id":)" + getNumber(player) + R"(,"idempotency_key":)" + quoted("tournament:" + tournament + ":buy_in:" + getNumber(player)) +
    R"(,"tournament_id":)" + quoted(tournament) + R"(,"session_id":)" + quoted(session) +
    (entry ? R"(,"waitlist_entry_id":)" + quoted(*entry) : std::string()) + R"(,"buy_in":)" + fundsJson(kEur, buyIn) + R"(,"fee":)" + fundsJson(kEur, fee) +
    R"(,"chips":)" + fundsJson(kChips, chips) + R"(,"reason_id":)" + reasonNumber(UpdateBalanceReason::BuyIn) + "}");
}

TournamentClosed closing(const std::string& tournament) noexcept
{
  return test::request<TournamentClosedValidator>(R"({"money_config":)" + moneyJson(kEur) + R"(,"tournament_id":)" + quoted(tournament) + R"(,"chip_config":)" +
                                                  moneyJson(kChips) + "}");
}

} // namespace

TEST(Tournament, PoolFeeAndChipsFromBuyInToClose)
{
  MemoryLedger memoryLedger;
  memoryLedger.fund(alice, 110);
  expectPosted(reserve(memoryLedger, alice, "e1", 110));
  expectPosted(memoryLedger.ledger.post(LedgerService::planTournamentBoughtIn(registration(alice, "T1", "tt1", 100, 10, 1500, "e1"))));
  memoryLedger.fund(bob, 110);
  expectPosted(memoryLedger.ledger.post(LedgerService::planTournamentBoughtIn(registration(bob, "T1", "tt1", 100, 10, 1500))));
  const Account tournamentPoolAccount = getTournamentPoolAccount(strong<ExternalRefId>("T1"), kEur);
  EXPECT_EQ(memoryLedger.getBalance(tournamentPoolAccount), 200);
  EXPECT_EQ(memoryLedger.shardsBalance(AccountType::HouseFeeIncome), 20);
  EXPECT_EQ(memoryLedger.getBalance(inPlayAccount(alice, "tt1", kChips)), 1500);
  EXPECT_FALSE(isOpen(memoryLedger, waitlistAccount(alice, "e1")));

  // A hand in chips: A busts and leaves.
  const PokerHandNetsSettled hand =
    handOf("tt1", "th1", kChips, 0, {handPlayer(alice, kChips, -1500, 0, true), handPlayer(bob, kChips, 1500)}, UpdateBalanceReason::ShowdownWinLoss);

  const Result<JournalEntrySpec> spec = LedgerService::planPokerHandNetsSettled(hand);
  ASSERT_TRUE(spec.ok()) << spec.error;
  expectPosted(memoryLedger.ledger.post(*spec.value));
  EXPECT_FALSE(isOpen(memoryLedger, inPlayAccount(alice, "tt1", kChips)));

  // B wins: chips burned, a prize above the pool (the house covers the overlay), the tournament closes.
  expectPosted(memoryLedger.ledger.post(LedgerService::planTournamentCashedOut(test::request<TournamentCashedOutValidator>(
    R"({"player_id":)" + getNumber(bob) + R"(,"idempotency_key":"T1:burn:2","tournament_id":"T1","session_id":"tt1","money_config":)" + moneyJson(kChips) +
    "}"))));
  expectPosted(memoryLedger.ledger.post(LedgerService::planTournamentPrizeAwarded(test::request<TournamentPrizeAwardedValidator>(
    R"({"player_id":)" + getNumber(bob) + R"(,"tournament_id":"T1","prize_id":"1","funds":)" + fundsJson(kEur, 250) + "}"))));
  EXPECT_EQ(memoryLedger.available(bob), 250);
  EXPECT_EQ(memoryLedger.getBalance(getHouseOverlayExpenseAccount(kEur, strong<ExternalRefId>("T1"))), -50);
  // The prize emptied the pool: closing moves nothing, but closes the pool and the chip issuer.
  const PostingOutcome closed = memoryLedger.ledger.post(LedgerService::planTournamentClosed(closing("T1")));
  EXPECT_EQ(closed.result(), PostingResult::NothingToPost) << test::refusalWords(closed);
  EXPECT_EQ(closed.closed().size(), 2u);
  EXPECT_EQ(memoryLedger.ledger.post(LedgerService::planTournamentClosed(closing("T1"))).result(), PostingResult::NothingToPost) << "repeatable";
  EXPECT_FALSE(isOpen(memoryLedger, tournamentPoolAccount));
  EXPECT_FALSE(isOpen(memoryLedger, getTournamentChipIssuerAccount(strong<ExternalRefId>("T1"), kChips)));
  expectClean(memoryLedger);
}

TEST(Tournament, RefundReturnsBuyInAndFeeAndBurnsTheChips)
{
  MemoryLedger memoryLedger;
  memoryLedger.fund(carol, 55);
  expectPosted(memoryLedger.ledger.post(LedgerService::planTournamentBoughtIn(registration(carol, "T2", "tt2", 50, 5, 1000))));

  const TournamentRefunded refund = test::request<TournamentRefundedValidator>(
    R"({"player_id":)" + getNumber(carol) + R"(,"idempotency_key":)" + quoted("tournament:T2:refund:" + getNumber(carol)) +
    R"(,"tournament_id":"T2","session_id":"tt2","buy_in":)" + fundsJson(kEur, 50) + R"(,"fee":)" + fundsJson(kEur, 5) + R"(,"reason_id":)" +
    reasonNumber(UpdateBalanceReason::TournamentLogicErrorRestore) + R"(,"chip_config":)" + moneyJson(kChips) + "}");

  expectPosted(memoryLedger.ledger.post(LedgerService::planTournamentRefunded(refund)));
  EXPECT_EQ(memoryLedger.available(carol), 55);
  EXPECT_FALSE(isOpen(memoryLedger, inPlayAccount(carol, "tt2", kChips)));
  EXPECT_EQ(memoryLedger.getBalance(getTournamentChipIssuerAccount(strong<ExternalRefId>("T2"), kChips)), 0);
  expectClean(memoryLedger);
}

TEST(Tournament, ClosingRefusesChipsStillInPlay)
{
  MemoryLedger memoryLedger;
  memoryLedger.fund(carol, 10);
  expectPosted(memoryLedger.ledger.post(LedgerService::planTournamentBoughtIn(registration(carol, "T3", "tt3", 10, 0, 100))));
  EXPECT_EQ(memoryLedger.ledger.post(LedgerService::planTournamentClosed(closing("T3"))).result(), PostingResult::PreconditionFailed);
}

// --- Casino --------------------------------------------------------------------------------------

namespace
{
const std::string kAggregator = "slotegrator";

// The aggregator's clearing balance: the sum of its shards.
std::int64_t clearingBalance(const MemoryLedger& memoryLedger) noexcept
{
  std::int64_t sum = 0;
  for (const Account& shardAccount : test::aggregatorClearingAccounts(kAggregator))
  {
    sum += memoryLedger.getBalance(shardAccount).value();
  }

  return sum;
}

// A casino round's fields (CasinoRound) for callback `callbackId` of round `roundId`, with the bonus
// that owns it, if any.
std::string roundJson(const std::uint64_t player,
                      const std::string& roundId,
                      const std::string& callbackId,
                      const UpdateBalanceReason why,
                      const std::optional<std::string>& bonus = std::nullopt) noexcept
{
  return R"({"player_id":)" + getNumber(player) + R"(,"aggregator_id":)" + quoted(kAggregator) + R"(,"round_id":)" + quoted(roundId) +
         R"(,"aggregator_tx_id":)" + quoted(callbackId) + (bonus ? R"(,"bonus_id":)" + quoted(*bonus) : std::string()) + R"(,"reason_id":)" + reasonNumber(why);
}

PostingOutcome bet(MemoryLedger& memoryLedger,
                   const std::uint64_t player,
                   const std::string& roundId,
                   const std::string& callbackId,
                   const std::int64_t stake,
                   const bool partial,
                   const std::optional<std::string>& bonus) noexcept
{
  const UpdateBalanceReason why = partial ? UpdateBalanceReason::CasinoWageringBet : UpdateBalanceReason::CasinoBet;
  return memoryLedger.ledger.post(LedgerService::planCasinoBetPlaced(test::request<CasinoBetPlacedValidator>(
    roundJson(player, roundId, callbackId, why, bonus) + R"(,"stake":)" + fundsJson(kEur, stake) + (partial ? R"(,"partial":true})" : "}"))));
}

PostingOutcome win(MemoryLedger& memoryLedger,
                   const std::uint64_t player,
                   const std::string& roundId,
                   const std::string& callbackId,
                   const std::int64_t amount,
                   const std::optional<std::string>& bonus) noexcept
{
  return memoryLedger.ledger.post(LedgerService::planCasinoWinPaid(test::request<CasinoWinPaidValidator>(
    roundJson(player, roundId, callbackId, UpdateBalanceReason::CasinoWin, bonus) + R"(,"funds":)" + fundsJson(kEur, amount) + "}")));
}

PostingOutcome
realBet(MemoryLedger& memoryLedger, const std::uint64_t player, const std::string& callbackId, const std::int64_t stake, const bool partial = false) noexcept
{
  return bet(memoryLedger, player, "r-" + callbackId, callbackId, stake, partial, std::nullopt);
}

PostingOutcome realWin(MemoryLedger& memoryLedger, const std::uint64_t player, const std::string& callbackId, const std::int64_t amount) noexcept
{
  return win(memoryLedger, player, "r-" + callbackId, callbackId, amount, std::nullopt);
}

// What a rollback of the callbacks `callbackIds` acts on.
test::RollbackTargets targetsOf(MemoryLedger& memoryLedger, const std::vector<std::string>& callbackIds) noexcept
{
  const auto accountOf = [&memoryLedger](const AccountId& id) noexcept -> std::optional<Account>
  {
    const boxpp::StorageResult<std::optional<AccountData>> account = memoryLedger.storage->getAccount(id);
    const std::optional<AccountData>* const data                   = boxpp::valueOf(account);
    return data && data->has_value() ? std::optional<Account>(AccountDataValidator::toAccount(**data)) : std::nullopt;
  };

  test::RollbackTargets targets;
  for (const std::string& callbackId : callbackIds)
  {
    const std::vector<JournalEntryData> journalEntriesByLink = memoryLedger.getJournalEntriesByLink(getAggregatorTxLink(strong<ExternalRefId>(callbackId)));
    EXPECT_EQ(journalEntriesByLink.size(), 1u);
    const JournalEntryData* const entry = test::modelAt(journalEntriesByLink, 0);
    if (!entry)
    {
      continue;
    }

    const std::vector<RolledBack> legs = casino::getLegs(*entry, accountOf);
    targets.legs.insert(targets.legs.end(), legs.begin(), legs.end());
    targets.entries.push_back(entry->id());
  }

  return targets;
}

// Rolls back the callbacks `targetCallbackIds` (EUR) with callback `callbackId` of round `roundId`.
PostingOutcome rollBack(MemoryLedger& memoryLedger,
                        const UpdateBalanceReason why,
                        const std::string& roundId,
                        const std::string& callbackId,
                        const std::vector<std::string>& targetCallbackIds,
                        const std::optional<std::string>& bonus = std::nullopt) noexcept
{
  std::string ids;
  for (const std::string& target : targetCallbackIds)
  {
    ids += (ids.empty() ? "" : ",") + quoted(target);
  }

  const test::RollbackTargets targets = targetsOf(memoryLedger, targetCallbackIds);

  const CasinoRolledBack request = test::request<CasinoRolledBackValidator>(roundJson(alice, roundId, callbackId, why, bonus) + R"(,"money_config":)" +
                                                                            moneyJson(kEur) + R"(,"target_tx_ids":[)" + ids + "]}");

  return memoryLedger.ledger.post(LedgerService::planCasinoRolledBack(request, targets.legs, targets.entries));
}
} // namespace

TEST(CasinoCompat, WageringBetTakesWhatTheRealWalletHolds)
{
  MemoryLedger memoryLedger;
  memoryLedger.fund(alice, 30);
  expectPosted(realBet(memoryLedger, alice, "tx1", 100, true));
  EXPECT_EQ(memoryLedger.available(alice), 0);
  EXPECT_EQ(clearingBalance(memoryLedger), 30);
  EXPECT_EQ(realBet(memoryLedger, alice, "tx2", 100, true).result(), PostingResult::PreconditionFailed) << "nothing left";
  EXPECT_EQ(realBet(memoryLedger, alice, "tx3", 100).result(), PostingResult::InsufficientFunds) << "a plain bet is all or nothing";
}

TEST(CasinoCompat, AZeroWinIsAcceptedAndPostsNothing)
{
  MemoryLedger memoryLedger;
  EXPECT_EQ(realWin(memoryLedger, alice, "tx0", 0).result(), PostingResult::NothingToPost);
}

TEST(CasinoCompat, RollbackOfSpentWinningsLeavesADebt)
{
  MemoryLedger memoryLedger;
  memoryLedger.fund(alice, 100);
  expectPosted(realBet(memoryLedger, alice, "b1", 100));
  expectPosted(realWin(memoryLedger, alice, "w1", 500));
  expectPosted(memoryLedger.ledger.post(LedgerService::planP2pTransferred(
    test::request<P2pTransferredValidator>(R"({"from_player_id":)" + getNumber(alice) + R"(,"to_player_id":)" + getNumber(bob) + R"(,"funds":)" +
                                           fundsJson(kEur, 450) + R"(,"idempotency_key":"p2p:1"})"))));

  expectPosted(rollBack(memoryLedger, UpdateBalanceReason::CasinoRollback, "r1", "rb1", {"b1", "w1"}));
  // The win (500) goes back, the stake (100) comes back: -400 for a player holding 50.
  EXPECT_EQ(memoryLedger.available(alice), 0);
  EXPECT_EQ(memoryLedger.getBalance(getPlayerDebtAccount(strong<PlayerId>(alice), kEur)), -350);
  EXPECT_EQ(clearingBalance(memoryLedger), 0);
  expectClean(memoryLedger);
}

// A round's bet, win and rollback book to one clearing account: the aggregator's shard of the round id.
TEST(CasinoCompat, ARoundBooksToItsOwnClearingShard)
{
  MemoryLedger memoryLedger;
  memoryLedger.fund(alice, 100);
  expectPosted(bet(memoryLedger, alice, "round-a", "b1", 40, false, std::nullopt));
  expectPosted(win(memoryLedger, alice, "round-a", "w1", 10, std::nullopt));
  expectPosted(rollBack(memoryLedger, UpdateBalanceReason::CasinoRollback, "round-a", "rb1", {"b1"}));
  const Account casinoAggregatorClearingAccount = getCasinoAggregatorClearingAccount(strong<AggregatorId>(kAggregator), kEur, strong<ExternalRefId>("round-a"));
  EXPECT_EQ(casinoAggregatorClearingAccount.ref().value(),
            kAggregator + ":" + std::to_string(getShard(strong<ExternalRefId>("round-a"), chart::getShardCount(AccountType::CasinoAggregatorClearing))));
  // The stake (40) came in and went back, the win (10) went out: all of it on the round's shard.
  EXPECT_EQ(memoryLedger.getBalance(casinoAggregatorClearingAccount), -10);
  EXPECT_EQ(clearingBalance(memoryLedger), -10);
  EXPECT_EQ(memoryLedger.available(alice), 110); // 100 - 40 + 10, and the stake back
  expectClean(memoryLedger);
}

TEST(CasinoCompat, AnAggregatorsRoundsSpreadOverItsShards)
{
  MemoryLedger memoryLedger;
  memoryLedger.fund(alice, 1000);
  for (std::uint32_t round = 0; round < 200; ++round)
  {
    expectPosted(bet(memoryLedger, alice, "round-" + getNumber(round), "b" + getNumber(round), 1, false, std::nullopt));
  }

  std::uint32_t shardsUsed = 0;
  for (const Account& shardAccount : test::aggregatorClearingAccounts(kAggregator))
  {
    shardsUsed += memoryLedger.getBalance(shardAccount) != 0 ? 1 : 0;
  }

  EXPECT_GT(shardsUsed, 48u) << "200 rounds over 64 shards";
  EXPECT_EQ(clearingBalance(memoryLedger), 200);
  expectClean(memoryLedger);
}

// An aggregator id is at most 61 characters: its clearing account's ref adds ':' and the shard.
TEST(CasinoCompat, AnAggregatorIdLeavesRoomForTheShard)
{
  const auto betAt = [](const std::string& aggregatorId) noexcept
  {
    return R"({"player_id":)" + getNumber(alice) + R"(,"aggregator_id":)" + quoted(aggregatorId) +
           R"(,"round_id":"round-long","aggregator_tx_id":"long-1","reason_id":)" + reasonNumber(UpdateBalanceReason::CasinoBet) + R"(,"stake":)" +
           fundsJson(kEur, 1) + "}";
  };

  EXPECT_TRUE(test::refused<CasinoBetPlacedValidator>(betAt(std::string(62, 'a'))));
  ASSERT_FALSE(test::refused<CasinoBetPlacedValidator>(betAt(std::string(61, 'a'))));
  MemoryLedger memoryLedger;
  memoryLedger.fund(alice, 1);
  expectPosted(memoryLedger.ledger.post(LedgerService::planCasinoBetPlaced(test::request<CasinoBetPlacedValidator>(betAt(std::string(61, 'a'))))));
}

// --- Casino bonus wallet v2 ----------------------------------------------------------------------

namespace
{
const std::string kBonus   = "bonus-1";
const std::string kDeposit = test::uuid(1); // the qualifying deposit's transaction

Account principalAccount() noexcept
{
  return getPlayerBonusDepositAccount(strong<PlayerId>(alice), kEur, strong<ExternalRefId>(kBonus));
}

Account heldAccount() noexcept
{
  return getPlayerBonusWinningsAccount(strong<PlayerId>(alice), kEur, strong<ExternalRefId>(kBonus));
}

Account allowanceAccount() noexcept
{
  return getBonusAllowanceAccount(strong<PlayerId>(alice), casino::getAllowanceMoneyConfig(kEur.currency_id()), strong<ExternalRefId>(kBonus));
}

Account forfeitAccount() noexcept
{
  return getHouseBonusForfeitAccount(kEur, strong<PlayerId>(alice));
}

// Activates `bonus` of alice in `moneyConfig`, with its cash-out cap and qualifying deposit when given.
PostingOutcome activate(MemoryLedger& memoryLedger,
                        const std::string& bonus,
                        const MoneyConfig& moneyConfig,
                        const std::optional<std::int64_t>& cap,
                        const std::optional<std::string>& deposit = std::nullopt) noexcept
{
  return memoryLedger.ledger.post(LedgerService::planCasinoBonusActivated(test::request<CasinoBonusActivatedValidator>(
    R"({"player_id":)" + getNumber(alice) + R"(,"bonus_id":)" + quoted(bonus) + (deposit ? R"(,"deposit_id":)" + quoted(*deposit) : std::string()) +
    R"(,"money_config":)" + moneyJson(moneyConfig) + (cap ? R"(,"cashout_cap":)" + fundsJson(moneyConfig, *cap) : std::string()) + "}")));
}

void activateWithDeposit(MemoryLedger& memoryLedger, const std::int64_t deposit, const std::int64_t cap) noexcept
{
  memoryLedger.fund(alice, deposit);
  expectPosted(memoryLedger.ledger.post(LedgerService::planCasinoDepositReserved(test::request<CasinoDepositReservedValidator>(
    R"({"player_id":)" + getNumber(alice) + R"(,"deposit_id":)" + quoted(kDeposit) + R"(,"funds":)" + fundsJson(kEur, deposit) + "}"))));
  expectPosted(activate(memoryLedger, kBonus, kEur, cap, kDeposit));
}

PostingOutcome walletWin(MemoryLedger& memoryLedger, const std::string& callbackId, const std::int64_t amount) noexcept
{
  return win(memoryLedger, alice, "r-" + callbackId, callbackId, amount, kBonus);
}

// The casino settles kBonus: `completed` or cancelled, with the bonus balance it settles (the
// operation's reason: CasinoBonusCompleted or CasinoBonusForfeiture).
PostingOutcome settle(MemoryLedger& memoryLedger, const std::string& settlementId, const std::int64_t bonusBalance, const bool completed) noexcept
{
  return memoryLedger.ledger.post(LedgerService::planCasinoBonusSettled(test::request<CasinoBonusSettledValidator>(
    R"({"player_id":)" + getNumber(alice) + R"(,"bonus_id":)" + quoted(kBonus) + R"(,"campaign_id":"welcome","settlement_id":)" + quoted(settlementId) +
    R"(,"bonus_balance":)" + fundsJson(kEur, bonusBalance) + R"(,"completed":)" + (completed ? "true" : "false") + "}")));
}
} // namespace

TEST(Wallet, DepositReservationBecomesThePrincipal)
{
  MemoryLedger memoryLedger;
  activateWithDeposit(memoryLedger, 1000, 5000);
  EXPECT_EQ(memoryLedger.available(alice), 0);
  EXPECT_EQ(memoryLedger.getBalance(principalAccount()), 1000);
  EXPECT_EQ(memoryLedger.getBalance(allowanceAccount()), 5000);
  EXPECT_EQ(memoryLedger.ledger
              .post(LedgerService::planCasinoDepositReleased(test::request<CasinoDepositReleasedValidator>(
                R"({"player_id":)" + getNumber(alice) + R"(,"money_config":)" + moneyJson(kEur) + R"(,"deposit_id":)" + quoted(kDeposit) + "}")))
              .result(),
            PostingResult::PreconditionFailed)
    << "a bonus took it";
}

TEST(Wallet, OneLiveBonusPerPlayerAndCurrency)
{
  MemoryLedger memoryLedger;
  activateWithDeposit(memoryLedger, 100, 500);
  EXPECT_EQ(activate(memoryLedger, "bonus-2", kEur, 500).result(), PostingResult::PreconditionFailed) << "the EUR slot is taken";
  expectPosted(activate(memoryLedger, "bonus-usd", kUsd, 500));
}

TEST(Wallet, StakesSpendPrincipalThenFreeMoneyThenHeldWinnings)
{
  MemoryLedger memoryLedger;
  activateWithDeposit(memoryLedger, 1000, 5000);
  memoryLedger.fund(alice, 500);
  expectPosted(walletWin(memoryLedger, "w1", 300));
  EXPECT_EQ(memoryLedger.getBalance(heldAccount()), 300);
  expectPosted(bet(memoryLedger, alice, "r", "s1", 1700, false, kBonus));
  EXPECT_EQ(memoryLedger.getBalance(principalAccount()), 0);
  EXPECT_EQ(memoryLedger.available(alice), 0);
  EXPECT_EQ(memoryLedger.getBalance(heldAccount()), 100);

  expectPosted(bet(memoryLedger, alice, "r", "s2", 1000, true, kBonus));
  EXPECT_EQ(memoryLedger.getBalance(heldAccount()), 0) << "the casino covers the rest from the bonus balance";

  // Rolling the first stake back while the bonus is live puts every part back where it was.
  expectPosted(rollBack(memoryLedger, UpdateBalanceReason::CasinoRefund, "r", "rb", {"s1"}, kBonus));
  EXPECT_EQ(memoryLedger.getBalance(principalAccount()), 1000);
  EXPECT_EQ(memoryLedger.available(alice), 500);
  EXPECT_EQ(memoryLedger.getBalance(heldAccount()), 200);
  expectClean(memoryLedger);
}

TEST(Wallet, CompletionReleasesWithinTheCapAndUnlocksThePrincipal)
{
  // The policy's worked example: D 1000, held 2500, bonus 4000, cap 5000 → 2500 + 2500 released,
  // 1500 of bonus money forfeited (it is the casino's), 6000 available.
  MemoryLedger memoryLedger;
  activateWithDeposit(memoryLedger, 1000, 5000);
  expectPosted(walletWin(memoryLedger, "w1", 2500));
  expectPosted(settle(memoryLedger, kBonus, 4000, true));
  EXPECT_EQ(memoryLedger.available(alice), 6000);
  EXPECT_EQ(memoryLedger.getBalance(getHouseBonusExpenseAccount(kEur, strong<ExternalRefId>("welcome"))), -2500);
  EXPECT_EQ(memoryLedger.getBalance(allowanceAccount()), 0);
  EXPECT_FALSE(isOpen(memoryLedger, heldAccount()));
  EXPECT_FALSE(isOpen(memoryLedger, principalAccount()));

  // A late win after completion: nothing left of the allowance, so it is forfeited.
  expectPosted(walletWin(memoryLedger, "w2", 100));
  EXPECT_EQ(memoryLedger.getBalance(forfeitAccount()), 100);
  // A late settle pays nothing either.
  EXPECT_EQ(settle(memoryLedger, "late-1", 50, true).result(), PostingResult::NothingToPost);
  expectClean(memoryLedger);
}

TEST(Wallet, CancellationForfeitsHeldWinningsAndFreesTheSlot)
{
  MemoryLedger memoryLedger;
  activateWithDeposit(memoryLedger, 1000, 5000);
  expectPosted(walletWin(memoryLedger, "w1", 300));
  expectPosted(settle(memoryLedger, "wallet-cancel", 0, false));
  EXPECT_EQ(memoryLedger.available(alice), 1000);
  EXPECT_EQ(memoryLedger.getBalance(forfeitAccount()), 300);
  EXPECT_FALSE(isOpen(memoryLedger, allowanceAccount()));

  // A win after the cancel is forfeited; rolling it back takes it from the forfeit.
  expectPosted(walletWin(memoryLedger, "w2", 40));
  expectPosted(rollBack(memoryLedger, UpdateBalanceReason::CasinoRollback, "r", "rb", {"w2"}, kBonus));
  EXPECT_EQ(memoryLedger.getBalance(forfeitAccount()), 300);
  EXPECT_EQ(memoryLedger.available(alice), 1000);

  expectPosted(activate(memoryLedger, "bonus-2", kEur, std::nullopt));
  expectClean(memoryLedger);
}

TEST(Wallet, PokerWinningsAreHeldWhileTheBonusIsLive)
{
  MemoryLedger memoryLedger;
  activateWithDeposit(memoryLedger, 100, 500);
  memoryLedger.fund(alice, 70);
  expectPosted(memoryLedger.ledger.post(LedgerService::planCasinoBonusWinHeld(test::request<CasinoBonusWinHeldValidator>(
    R"({"player_id":)" + getNumber(alice) + R"(,"idempotency_key":"poker/t1/h1/24","reason_id":)" + reasonNumber(UpdateBalanceReason::ShowdownWinLoss) +
    R"(,"bonus_id":)" + quoted(kBonus) + R"(,"funds":)" + fundsJson(kEur, 70) + "}"))));
  EXPECT_EQ(memoryLedger.getBalance(heldAccount()), 70);
  EXPECT_EQ(memoryLedger.available(alice), 0);
}

// --- Payments, managed players, FX, openings -----------------------------------------------------

namespace
{
// A payment's fields (Payment) for `player` through Skrill (1, its clearing accounts "Skrill:<shard>"): EUR
// `amount` of transaction `transactionId`, then `more` (",\"field\":…").
std::string skrillPayment(const std::uint64_t player, const std::int64_t amount, const std::string& transactionId, const std::string& more = {}) noexcept
{
  return R"({"player_id":)" + getNumber(player) + R"(,"funds":)" + fundsJson(kEur, amount) + R"(,"provider":1,"transaction_id":)" + quoted(transactionId) +
         more + "}";
}

PostingOutcome withdrawalRequest(
  MemoryLedger& memoryLedger, const std::uint64_t player, const std::int64_t amount, const std::string& transactionId, const std::string& more = {}) noexcept
{
  return memoryLedger.ledger.post(
    LedgerService::planWithdrawalRequested(test::request<WithdrawalRequestedValidator>(skrillPayment(player, amount, transactionId, more))));
}
} // namespace

TEST(PaymentsCompat, WithdrawalWithAConfirmedForfeiture)
{
  MemoryLedger memoryLedger;
  memoryLedger.fund(alice, 100);
  expectPosted(withdrawalRequest(memoryLedger, alice, 60, test::uuid(11), R"(,"bonus_forfeiture":)" + fundsJson(kEur, 10)));
  EXPECT_EQ(memoryLedger.available(alice), 30);
  EXPECT_EQ(memoryLedger.getBalance(getPlayerPendingWithdrawalAccount(strong<PlayerId>(alice), kEur)), 60);
  EXPECT_EQ(memoryLedger.getBalance(getHouseBonusForfeitAccount(kEur, strong<PlayerId>(alice))), 10);
}

TEST(ManagedCompat, FlushTakesEverythingUnderTheLock)
{
  MemoryLedger memoryLedger;

  const auto flush = [&memoryLedger](const std::string& key) noexcept
  {
    return memoryLedger.ledger.post(LedgerService::planManagedFlushed(test::request<ManagedFlushedValidator>(
      R"({"player_id":)" + getNumber(alice) + R"(,"idempotency_key":)" + quoted(key) + R"(,"money_config":)" + moneyJson(kEur) + "}")));
  };

  expectPosted(memoryLedger.ledger.post(LedgerService::planManagedToppedUp(
    test::request<ManagedToppedUpValidator>(R"({"player_id":)" + getNumber(alice) + R"(,"idempotency_key":"top-up:1","funds":)" + fundsJson(kEur, 70) + "}"))));
  expectPosted(flush("flush:1"));
  EXPECT_EQ(memoryLedger.available(alice), 0);
  EXPECT_EQ(flush("flush:2").result(), PostingResult::NothingToPost);
}

TEST(FxCompat, ConversionBooksBothHalves)
{
  MemoryLedger memoryLedger;
  memoryLedger.fund(alice, 100);
  expectPosted(memoryLedger.ledger.post(LedgerService::planCurrencyConverted(
    test::request<CurrencyConvertedValidator>(R"({"player_id":)" + getNumber(alice) + R"(,"idempotency_key":"fx:1","from":)" + fundsJson(kEur, 100) +
                                              R"(,"to":)" + fundsJson(kUsd, 110) + R"(,"rate":"1.1"})"))));
  EXPECT_EQ(memoryLedger.available(alice, kEur), 0);
  EXPECT_EQ(memoryLedger.available(alice, kUsd), 110);
  expectClean(memoryLedger);
}

TEST(OpeningsCompat, AStartingGrantAndAPresavedBalanceOnTheSameAccount)
{
  MemoryLedger memoryLedger;

  const auto opening = [&memoryLedger](const UpdateBalanceReason why, const std::int64_t amount, const std::string& key) noexcept
  {
    return memoryLedger.ledger.post(LedgerService::planBalanceOpened(
      test::request<BalanceOpenedValidator>(R"({"player_id":)" + getNumber(alice) + R"(,"idempotency_key":)" + quoted(key) + R"(,"reason_id":)" +
                                            reasonNumber(why) + R"(,"funds":)" + fundsJson(test::kPlay, amount) + "}")));
  };

  expectPosted(opening(UpdateBalanceReason::Initial, 1000, "initial:1"));
  expectPosted(opening(UpdateBalanceReason::PresavedBalance, 250, "presaved:1"));
  EXPECT_EQ(memoryLedger.available(alice, test::kPlay), 1250);
}

// --- Withdrawal revision (HANDOVER D-R4) ---------------------------------------------------------

TEST(WithdrawalRevision, IsTheLatestWithdrawalRequestEntry)
{
  MemoryLedger memoryLedger;
  memoryLedger.fund(alice, 1000);
  EXPECT_EQ(memoryLedger.getLatestJournalEntry(alice, AccountType::PlayerPendingWithdrawal, LedgerOperation::WithdrawalRequested), std::nullopt);
  const PostingOutcome firstRequest = withdrawalRequest(memoryLedger, alice, 100, test::uuid(21));
  expectPosted(firstRequest);
  EXPECT_EQ(memoryLedger.getLatestJournalEntry(alice, AccountType::PlayerPendingWithdrawal, LedgerOperation::WithdrawalRequested),
            firstRequest.journal_entry_id());
  const PostingOutcome secondRequest = withdrawalRequest(memoryLedger, alice, 50, test::uuid(22));
  expectPosted(secondRequest);
  EXPECT_EQ(memoryLedger.getLatestJournalEntry(alice, AccountType::PlayerPendingWithdrawal, LedgerOperation::WithdrawalRequested),
            secondRequest.journal_entry_id());
  EXPECT_EQ(memoryLedger.getLatestJournalEntry(bob, AccountType::PlayerPendingWithdrawal, LedgerOperation::WithdrawalRequested), std::nullopt);
}

// --- Overflow ------------------------------------------------------------------------------------
// The API takes any int64 an amount's type allows, so an operation that adds, negates or scales them
// refuses the request (Invalid) instead of wrapping around.

TEST(Overflow, ExtremeAmountsAreRefusedNotWrapped)
{
  constexpr std::int64_t kMin = std::numeric_limits<std::int64_t>::min();
  constexpr std::int64_t kMax = std::numeric_limits<std::int64_t>::max();
  MemoryLedger memoryLedger;

  EXPECT_EQ(memoryLedger.ledger
              .post(LedgerService::planBalanceAdjusted(test::request<BalanceAdjustedValidator>(
                R"({"player_id":)" + getNumber(alice) + R"(,"idempotency_key":"adj-min","reason_id":)" + reasonNumber(UpdateBalanceReason::ManualBalanceEdit) +
                R"(,"funds":)" + fundsJson(kEur, kMin) + R"(,"actor":"admin:7","comment":"support ticket 42"})")))
              .result(),
            PostingResult::Invalid)
    << "-INT64_MIN has no value";

  const std::string feeAndTax = R"(,"fee_to_house":)" + fundsJson(kEur, kMax) + R"(,"tax":)" + fundsJson(kEur, kMax) + R"(,"tax_country":"BR")";
  EXPECT_EQ(
    memoryLedger.ledger.post(LedgerService::planWithdrawalPaid(test::request<WithdrawalPaidValidator>(skrillPayment(alice, 100, test::uuid(31), feeAndTax))))
      .result(),
    PostingResult::Invalid)
    << "fee + tax would overflow";

  const PokerHandNetsSettled nets =
    handOf("t9", "h9", kEur, 0, {handPlayer(alice, kEur, kMax, 1), handPlayer(bob, kEur, kMax, 1), handPlayer(carol, kEur, kMin, 1)});

  EXPECT_EQ(memoryLedger.ledger.post(LedgerService::planPokerHandNetsSettled(nets)).result(), PostingResult::Invalid) << "the nets' sum overflows";

  const std::int64_t rake          = kMax / 1'000'000 + 1;
  const PokerHandNetsSettled raked = handOf("t9", "h10", kEur, rake, {handPlayer(alice, kEur, -rake, 1), handPlayer(bob, kEur, 0, 1)});
  EXPECT_EQ(memoryLedger.ledger.post(LedgerService::planPokerHandNetsSettled(raked)).result(), PostingResult::Invalid) << "rake x 10^6 overflows";
  expectClean(memoryLedger);
}
