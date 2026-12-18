#include "HandSettlementValidator.hpp"
#include "PokerBoughtInValidator.hpp"
#include "PokerCashedOutValidator.hpp"
#include "PokerRestoredValidator.hpp"
#include "PokerWaitlistReservedValidator.hpp"
#include "PokerWaitlistReturnedValidator.hpp"
#include "PotContributionValidator.hpp"
#include "PotValidator.hpp"
#include "PotWinnerValidator.hpp"
#include "logic/core/ProtocolTypes.hpp"
#include "logic/operations/Accounts.hpp"
#include "logic/operations/Links.hpp"
#include "logic/operations/Shards.hpp"
#include "logic/operations/chart/RakePoints.hpp"
#include "logic/operations/chart/ShardCount.hpp"
#include "logic/operations/poker/AllocateHand.hpp"
#include "logic/operations/poker/PokerOperations.hpp"
#include "service/LedgerService.hpp"
#include "service/reconcile/IsClean.hpp"
#include "support/LedgerAnswers.hpp"
#include "support/MemoryLedger.hpp"
#include "support/RequestJson.hpp"
#include "support/TestAccess.hpp"
#include "support/TestMoney.hpp"
#include "support/TestValues.hpp"

#include <cstdint>
#include <map>
#include <optional>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include <boxpp/adapters/json/NlohmannJsonReader.hpp>
#include <gtest/gtest.h>

using namespace ledger;
using namespace ledger::chart;
using namespace ledger::operations::poker;
using ledger::test::kEur;
using ledger::test::MemoryLedger;

namespace
{

constexpr std::uint64_t alice = 1;
constexpr std::uint64_t bob   = 2;
constexpr std::uint64_t carol = 3;

Account inPlayAccount(const std::uint64_t player, const std::string& table = "t1") noexcept
{
  return operations::getPlayerInPlayAccount(test::strong<ledger_api::PlayerId>(player), kEur, test::strong<ExternalRefId>(table));
}

void seat(MemoryLedger& memoryLedger, const std::uint64_t player, const std::int64_t chips, const std::string& table = "t1") noexcept
{
  memoryLedger.fund(player, chips);
  const std::string playerText = std::to_string(player);

  const PostingOutcome boughtInOutcome = memoryLedger.ledger.post(LedgerService::planPokerBoughtIn(
    test::request<PokerBoughtInValidator>(R"({"player_id":)" + playerText + R"(,"idempotency_key":"buyin:)" + table + ":" + playerText +
                                          R"(","reason_id":12,"table_id":")" + table + R"(","funds":)" + test::fundsJson(kEur, chips) + "}")));

  ASSERT_EQ(boughtInOutcome.result(), PostingResult::Posted) << test::refusalWords(boughtInOutcome);
}

// The restore of `player`'s chips at table `table` (EUR) in restore run `run`.
PokerRestored restoreOf(const std::uint64_t player, const std::string& table, const std::string& run) noexcept
{
  return test::request<PokerRestoredValidator>(R"({"player_id":)" + std::to_string(player) + R"(,"money_config":)" + test::moneyJson(kEur) +
                                               R"(,"kind":1,"ref":")" + table + R"(","restore_run_id":")" + run + R"("})");
}

// A pot's JSON: its rake, contributions and winners (JSON arrays).
std::string potJson(const std::int64_t rake, const std::string& contributions, const std::string& winners) noexcept
{
  return R"({"rake":)" + std::to_string(rake) + R"(,"contributions":)" + contributions + R"(,"winners":)" + winners + "}";
}

// A hand at table t1 in EUR (16 rake shards, reason WinLoss): its pots and the game server's
// reported results (JSON arrays).
std::string handJson(const std::string& handId, const std::string& pots, const std::string& reportedNets = "[]", const std::int64_t reportedRake = 0) noexcept
{
  return R"({"table_id":"t1","hand_id":")" + handId + R"(","money_config":)" + test::moneyJson(kEur) + R"(,"pots":)" + pots + R"(,"reported_nets":)" +
         reportedNets + R"(,"reported_rake":)" + std::to_string(reportedRake) + R"(,"reason_id":)" +
         std::to_string(ledger_api::toInt(UpdateBalanceReason::WinLoss)) + "}";
}

HandSettlement hand(const std::string& handId, const std::string& pots, const std::string& reportedNets = "[]", const std::int64_t reportedRake = 0) noexcept
{
  return test::request<HandSettlementValidator>(handJson(handId, pots, reportedNets, reportedRake));
}

// Appendix F §F.2's pot: A put in 50, B put in 30 (its contributions), C wins (its winners).
const std::string kDocContributions = R"([{"player_id":1,"amount":50},{"player_id":2,"amount":30}])";
const std::string kCarolWins        = R"([{"player_id":3,"share":1}])";

// Appendix F §F.2: pot 80, A put in 50, B put in 30, C wins, rake 3; the game server reports C's net
// as `carolNet` and the rake as `reportedRake`.
HandSettlement docExample(const std::int64_t carolNet = 77, const std::int64_t reportedRake = 3) noexcept
{
  return hand("h1",
              "[" + potJson(3, kDocContributions, kCarolWins) + "]",
              R"([{"player_id":1,"net":-50},{"player_id":2,"net":-30},{"player_id":3,"net":)" + std::to_string(carolNet) + "}]",
              reportedRake);
}

// Player `player`'s net in an allocation, or a failed expectation and 0 when the allocation moves
// none of `player`'s chips.
std::int64_t netOf(const HandAllocation& allocation, const std::uint64_t player) noexcept
{
  for (const PlayerNet& net : allocation.nets())
  {
    if (net.player_id().value() == player)
    {
      return net.net().value();
    }
  }

  ADD_FAILURE() << "no net for player " << player;
  return 0;
}

PotContribution contribution(const std::uint64_t player, const std::int64_t amount) noexcept
{
  return test::make<PotContributionValidator>({
    .player_id = test::strong<ledger_api::PlayerId>(player),
    .amount    = test::strong<PositiveCents>(amount),
  });
}

PotWinner winner(const std::uint64_t player, const std::uint32_t share) noexcept
{
  return test::make<PotWinnerValidator>({
    .player_id = test::strong<ledger_api::PlayerId>(player),
    .share     = test::strong<ledger_api::PotShare>(share),
  });
}

} // namespace

TEST(HandAllocation, DocExampleIsPairwiseAndExact)
{
  const Result<HandAllocation> allocated = allocateHand(docExample());
  ASSERT_TRUE(allocated.ok()) << allocated.error;
  const HandAllocation& allocation = *allocated.value;
  // Rake 3 split 1.875 / 1.125 → largest remainder gives the odd chip to A.
  using Edge = std::pair<std::uint64_t, std::optional<std::uint64_t>>;
  std::map<Edge, std::int64_t> edges;
  for (const HandEdge& edge : allocation.edges())
  {
    edges.try_emplace(Edge{edge.from_player_id().value(), test::plainValue(edge.to_player_id())}, 0).first->second += edge.amount().value();
  }

  EXPECT_EQ(test::countOf(edges, Edge{alice, std::nullopt}), 2);
  EXPECT_EQ(test::countOf(edges, Edge{bob, std::nullopt}), 1);
  EXPECT_EQ(test::countOf(edges, Edge{alice, carol}), 48);
  EXPECT_EQ(test::countOf(edges, Edge{bob, carol}), 29);
  EXPECT_EQ(netOf(allocation, alice), -50);
  EXPECT_EQ(netOf(allocation, bob), -30);
  EXPECT_EQ(netOf(allocation, carol), 77);
  EXPECT_EQ(allocation.rake().value(), 3);
}

TEST(HandAllocation, SidePotsAreAllocatedSeparately)
{
  // A all-in 20; B and C 50 each. A wins the main pot (rake 3), B wins the side pot.
  const Result<HandAllocation> allocation = allocateHand(
    hand("h2",
         "[" + potJson(3, R"([{"player_id":1,"amount":20},{"player_id":2,"amount":20},{"player_id":3,"amount":20}])", R"([{"player_id":1,"share":1}])") + "," +
           potJson(0, R"([{"player_id":2,"amount":30},{"player_id":3,"amount":30}])", R"([{"player_id":2,"share":1}])") + "]"));

  ASSERT_TRUE(allocation.ok()) << allocation.error;
  EXPECT_EQ(netOf(*allocation.value, alice), 37);
  EXPECT_EQ(netOf(*allocation.value, bob), 10);
  EXPECT_EQ(netOf(*allocation.value, carol), -50);
  for (const HandEdge& edge : allocation.value->edges())
  {
    const std::optional<std::uint64_t> to = test::plainValue(edge.to_player_id());
    if (to == bob)
    {
      EXPECT_EQ(edge.pot(), 1u) << "bob only wins from the side pot";
    }

    EXPECT_NE(to, std::optional<std::uint64_t>(edge.from_player_id().value())) << "no self transfers";
  }
}

TEST(HandAllocation, SplitPotIsDeterministic)
{
  const HandSettlement splitPot = hand(
    "h3", "[" + potJson(1, R"([{"player_id":1,"amount":50},{"player_id":2,"amount":50}])", R"([{"player_id":1,"share":1},{"player_id":2,"share":1}])") + "]");

  const Result<HandAllocation> first  = allocateHand(splitPot);
  const Result<HandAllocation> second = allocateHand(splitPot);
  ASSERT_TRUE(first.ok());
  ASSERT_TRUE(second.ok());
  ASSERT_EQ(first.value->edges().size(), second.value->edges().size());
  for (std::uint64_t i = 0; i < first.value->edges().size(); ++i)
  {
    const HandEdge* const firstEdge  = test::modelAt(first.value->edges(), i);
    const HandEdge* const secondEdge = test::modelAt(second.value->edges(), i);
    ASSERT_TRUE(firstEdge && secondEdge);
    EXPECT_EQ(firstEdge->amount().value(), secondEdge->amount().value());
  }

  EXPECT_EQ(netOf(*first.value, alice) + netOf(*first.value, bob), -1);
}

TEST(HandAllocation, RejectsInconsistentInput)
{
  // Hand h1 with `pot` as its only pot (the allocation reads no reported results).
  const auto withMainPot = [](const std::string& pot) noexcept
  {
    return hand("h1", "[" + pot + "]");
  };

  EXPECT_FALSE(allocateHand(withMainPot(potJson(81, kDocContributions, kCarolWins))).ok());
  EXPECT_FALSE(allocateHand(withMainPot(potJson(3, kDocContributions, "[]"))).ok());
  EXPECT_FALSE(
    allocateHand(withMainPot(potJson(3, R"([{"player_id":1,"amount":50},{"player_id":2,"amount":30},{"player_id":1,"amount":1}])", kCarolWins))).ok())
    << "player contributes twice";
  // A contribution of 0 isn't a PotContribution (PositiveCents): the hand itself is refused.
  EXPECT_FALSE(HandSettlementValidator::create<boxpp::NlohmannJsonReader>(
                 handJson("h1", "[" + potJson(3, R"([{"player_id":1,"amount":0},{"player_id":2,"amount":30}])", kCarolWins) + "]"))
                 .model);
  EXPECT_FALSE(allocateHand(hand("h1", "[]")).ok());
}

TEST(HandAllocation, RandomHandsConserveChips)
{
  std::mt19937 random(7);
  for (std::uint32_t handNumber = 0; handNumber < 2000; ++handNumber)
  {
    const std::uint32_t potCount = random() % 3 + 1;
    std::vector<Pot> pots;
    std::int64_t rake = 0;
    for (std::uint32_t pot = 0; pot < potCount; ++pot)
    {
      const std::uint32_t contributors = random() % 6 + 2;
      std::vector<PotContribution> contributions;
      std::int64_t total = 0;
      for (std::uint32_t i = 0; i < contributors; ++i)
      {
        const std::int64_t amount = static_cast<std::int64_t>(random() % 1000) + 1;
        contributions.push_back(contribution(i + 1, amount));
        total += amount;
      }

      const std::uint32_t winnerDraws = random() % 3 + 1;
      std::map<std::uint64_t, std::uint32_t> shares; // by player; a player drawn twice keeps the first share
      for (std::uint32_t i = 0; i < winnerDraws; ++i)
      {
        const std::uint64_t who   = random() % 9 + 1;
        const std::uint32_t share = random() % 3 + 1;
        shares.try_emplace(who, share);
      }

      std::vector<PotWinner> winners;
      for (const auto& [who, share] : shares)
      {
        winners.push_back(winner(who, share));
      }

      const std::int64_t potRake = static_cast<std::int64_t>(random() % static_cast<std::uint64_t>(total / 10 + 1));
      rake += potRake;
      pots.push_back(test::make<PotValidator>({
        .rake          = test::strong<ledger_api::CentsOrZero>(potRake),
        .contributions = contributions,
        .winners       = winners,
      }));
    }

    const Result<HandAllocation> allocation = allocateHand(test::make<HandSettlementValidator>({
      .table_id      = test::strong<ExternalRefId>("t1"),
      .hand_id       = test::strong<ExternalRefId>("h" + std::to_string(handNumber)),
      .money_config  = kEur,
      .pots          = pots,
      .reported_nets = {},
      .reported_rake = test::strong<ledger_api::CentsOrZero>(0),
      .reason_id     = UpdateBalanceReason::WinLoss,
    }));

    ASSERT_TRUE(allocation.ok()) << allocation.error;
    std::int64_t netSum = 0;
    for (const PlayerNet& net : allocation.value->nets())
    {
      netSum += net.net().value();
    }

    EXPECT_EQ(netSum, -rake);
    std::int64_t rakeEdges = 0;
    for (const HandEdge& edge : allocation.value->edges())
    {
      EXPECT_GT(edge.amount().value(), 0);
      if (!edge.to_player_id())
      {
        rakeEdges += edge.amount().value();
      }
    }

    EXPECT_EQ(rakeEdges, rake);
  }
}

TEST(Poker, CashGameRoundTrip)
{
  MemoryLedger memoryLedger;
  seat(memoryLedger, alice, 100);
  seat(memoryLedger, bob, 100);
  seat(memoryLedger, carol, 100);
  EXPECT_EQ(memoryLedger.available(alice), 0);

  const Result<JournalEntrySpec> settlement = handSettled(docExample());
  ASSERT_TRUE(settlement.ok()) << settlement.error;
  const PostingOutcome settled = memoryLedger.ledger.post(*settlement.value);
  ASSERT_EQ(settled.result(), PostingResult::Posted) << test::refusalWords(settled);
  EXPECT_EQ(memoryLedger.getBalance(inPlayAccount(alice)), 50);
  EXPECT_EQ(memoryLedger.getBalance(inPlayAccount(bob)), 70);
  EXPECT_EQ(memoryLedger.getBalance(inPlayAccount(carol)), 177);
  EXPECT_EQ(memoryLedger.getBalance(operations::getHouseRakeAccount(kEur, test::strong<ExternalRefId>("h1"))), 3);

  // The journal entry records who paid whom, per pot, and links table and hand; then each raked
  // player's rake points (exact here: rake x 10^6), which carry no pot.
  const std::optional<JournalEntryData> journalEntry = memoryLedger.getJournalEntry(settled);
  ASSERT_TRUE(journalEntry);
  ASSERT_EQ(journalEntry->transfers().size(), 6u);
  for (std::uint64_t i = 0; i < 4; ++i)
  {
    const TransferData* const transfer = test::modelAt(journalEntry->transfers(), i);
    ASSERT_TRUE(transfer);
    EXPECT_EQ(test::plainValue(transfer->group_ref()), "0");
  }

  for (std::uint64_t i = 4; i < 6; ++i)
  {
    const TransferData* const transfer = test::modelAt(journalEntry->transfers(), i);
    ASSERT_TRUE(transfer);
    EXPECT_EQ(test::plainValue(transfer->group_ref()), std::nullopt);
  }

  const std::optional<MoneyConfig> rakePointsMoneyConfig = getRakePointsMoneyConfig(kEur);
  ASSERT_TRUE(rakePointsMoneyConfig);
  std::int64_t issued = 0;
  for (const std::uint64_t player : {alice, bob, carol})
  {
    issued += memoryLedger.getBalance(operations::getPlayerRakePointsAccount(test::strong<ledger_api::PlayerId>(player), *rakePointsMoneyConfig)).value();
  }

  EXPECT_EQ(issued, 3 * kRakePointsPerMinor);
  EXPECT_EQ(memoryLedger.getJournalEntriesByLink(operations::getGameRoundLink(test::strong<ExternalRefId>("h1"))).size(), 1u);
  EXPECT_EQ(memoryLedger.ledger.post(*settlement.value).result(), PostingResult::AlreadyPosted) << "a resent hand result posts nothing";

  ASSERT_EQ(memoryLedger.ledger
              .post(LedgerService::planPokerCashedOut(test::request<PokerCashedOutValidator>(
                R"({"player_id":3,"idempotency_key":"co:C","reason_id":15,"table_id":"t1","money_config":{"money_type_id":1,"currency_id":978}})")))
              .result(),
            PostingResult::Posted);
  EXPECT_EQ(memoryLedger.available(carol), 177);
  EXPECT_EQ(test::getStatusOf(memoryLedger.getAccount(inPlayAccount(carol))), AccountStatus::Closed);
  const ReconcileReport report = memoryLedger.reconcile();
  EXPECT_TRUE(ledger::isClean(report)) << test::findingsText(report);
}

TEST(Poker, SettlementRejectedWhenGameServerDisagrees)
{
  EXPECT_FALSE(handSettled(docExample(78)).ok());
  EXPECT_FALSE(handSettled(docExample(77, 2)).ok());
}

TEST(Poker, HandCantMoveChipsThePlayerDoesntHave)
{
  MemoryLedger memoryLedger;
  seat(memoryLedger, alice, 10); // only 10 on the table, but the hand says 50
  seat(memoryLedger, bob, 100);
  seat(memoryLedger, carol, 100);
  EXPECT_EQ(memoryLedger.ledger.post(handSettled(docExample())).result(), PostingResult::InsufficientFunds);
}

TEST(Poker, WaitlistToSeatAndRestore)
{
  MemoryLedger memoryLedger;
  memoryLedger.fund(alice, 100);
  ASSERT_EQ(memoryLedger.ledger
              .post(LedgerService::planPokerWaitlistReserved(test::request<PokerWaitlistReservedValidator>(
                R"({"player_id":1,"idempotency_key":"wr","waitlist_entry_id":"w1","funds":{"money_type_id":1,"currency_id":978,"amount":60}})")))
              .result(),
            PostingResult::Posted);
  EXPECT_EQ(memoryLedger.available(alice), 40);
  ASSERT_EQ(memoryLedger.ledger
              .post(boughtIn(test::strong<ledger_api::PlayerId>(alice),
                             kEur,
                             test::strong<ExternalRefId>("w1"),
                             test::strong<ExternalRefId>("t9"),
                             test::strong<IdempotencyKey>("seat")))
              .result(),
            PostingResult::Posted);
  EXPECT_EQ(memoryLedger.getBalance(inPlayAccount(alice, "t9")), 60);
  EXPECT_EQ(test::getStatusOf(memoryLedger.getAccount(
              operations::getPlayerInWaitlistAccount(test::strong<ledger_api::PlayerId>(alice), kEur, test::strong<ExternalRefId>("w1")))),
            AccountStatus::Closed);

  // Game server crash: the API restart returns hanging chips, once per restore run.
  ASSERT_EQ(memoryLedger.ledger.post(LedgerService::planPokerRestored(restoreOf(alice, "t9", "run-1"))).result(), PostingResult::Posted);
  EXPECT_EQ(memoryLedger.available(alice), 100);
  EXPECT_EQ(memoryLedger.ledger.post(LedgerService::planPokerRestored(restoreOf(alice, "t9", "run-1"))).result(), PostingResult::AlreadyPosted);
  EXPECT_EQ(memoryLedger.ledger.post(LedgerService::planPokerRestored(restoreOf(alice, "t9", "run-2"))).result(), PostingResult::PreconditionFailed)
    << "already closed";
}

TEST(Poker, WaitlistReturn)
{
  MemoryLedger memoryLedger;
  memoryLedger.fund(alice, 100);
  ASSERT_EQ(memoryLedger.ledger
              .post(LedgerService::planPokerWaitlistReserved(test::request<PokerWaitlistReservedValidator>(
                R"({"player_id":1,"idempotency_key":"wr","waitlist_entry_id":"w2","funds":{"money_type_id":1,"currency_id":978,"amount":30}})")))
              .result(),
            PostingResult::Posted);
  ASSERT_EQ(memoryLedger.ledger
              .post(LedgerService::planPokerWaitlistReturned(test::request<PokerWaitlistReturnedValidator>(
                R"({"player_id":1,"idempotency_key":"wret","money_config":{"money_type_id":1,"currency_id":978},"waitlist_entry_id":"w2"})")))
              .result(),
            PostingResult::Posted);
  EXPECT_EQ(memoryLedger.available(alice), 100);
}
