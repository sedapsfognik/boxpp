#include "HandSettlementValidator.hpp"
#include "PokerBoughtInValidator.hpp"
#include "PokerCashedOutValidator.hpp"
#include "PokerRestoredValidator.hpp"
#include "PokerWaitlistReservedValidator.hpp"
#include "PokerWaitlistReturnedValidator.hpp"
#include "PotContributionValidator.hpp"
#include "PotValidator.hpp"
#include "PotWinnerValidator.hpp"
#include "ledger/core/Amount.hpp"
#include "ledger/core/ProtocolTypes.hpp"
#include "ledger/reconcile/IsClean.hpp"
#include "ledger/templates/Accounts.hpp"
#include "ledger/templates/Links.hpp"
#include "ledger/templates/Shards.hpp"
#include "ledger/templates/chart/RakePoints.hpp"
#include "ledger/templates/poker/AllocateHand.hpp"
#include "ledger/templates/poker/PokerTemplates.hpp"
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
using namespace ledger::templates::poker;
using ledger::test::kEur;
using ledger::test::MemoryLedger;

namespace
{

constexpr std::uint64_t alice = 1;
constexpr std::uint64_t bob   = 2;
constexpr std::uint64_t carol = 3;

Account inPlayAccount(const std::uint64_t p, const std::string& table = "t1") noexcept
{
  return templates::playerInPlayAccount(test::strong<ledger_api::PlayerId>(p), kEur, test::strong<RefId>(table));
}

void seat(MemoryLedger& m, const std::uint64_t p, const Amount chips, const std::string& table = "t1") noexcept
{
  m.fund(p, chips);
  const std::string player = std::to_string(p);
  const auto out           = m.ledger.post(
    boughtIn(test::request<PokerBoughtInValidator>(R"({"player_id":)" + player + R"(,"idempotency_key":"buyin:)" + table + ":" + player +
                                                   R"(","reason_id":12,"table_id":")" + table + R"(","funds":)" + test::fundsJson(kEur, chips) + "}")));
  ASSERT_EQ(out.result(), PostingResult::Posted) << test::words(out);
}

// The restore of `p`'s chips at table `table` (EUR) in restore run `run`.
PokerRestored restoreOf(const std::uint64_t p, const std::string& table, const std::string& run) noexcept
{
  return test::request<PokerRestoredValidator>(R"({"player_id":)" + std::to_string(p) + R"(,"money_config":)" + test::moneyJson(kEur) + R"(,"kind":1,"ref":")" +
                                               table + R"(","restore_run_id":")" + run + R"("})");
}

// A pot's JSON: its rake, contributions and winners (JSON arrays).
std::string potJson(const Amount rake, const std::string& contributions, const std::string& winners) noexcept
{
  return R"({"rake":)" + std::to_string(rake) + R"(,"contributions":)" + contributions + R"(,"winners":)" + winners + "}";
}

// A hand at table t1 in EUR (16 rake shards, reason WinLoss): its pots and the game server's
// reported results (JSON arrays).
std::string handJson(const std::string& handId, const std::string& pots, const std::string& reportedNets = "[]", const Amount reportedRake = 0) noexcept
{
  return R"({"table_id":"t1","hand_id":")" + handId + R"(","money_config":)" + test::moneyJson(kEur) + R"(,"pots":)" + pots + R"(,"reported_nets":)" +
         reportedNets + R"(,"reported_rake":)" + std::to_string(reportedRake) + R"(,"rake_shards":16,"reason_id":)" +
         std::to_string(ledger_api::toInt(UpdateBalanceReason::WinLoss)) + "}";
}

HandSettlement hand(const std::string& handId, const std::string& pots, const std::string& reportedNets = "[]", const Amount reportedRake = 0) noexcept
{
  return test::request<HandSettlementValidator>(handJson(handId, pots, reportedNets, reportedRake));
}

// Appendix F §F.2's pot: A put in 50, B put in 30 (its contributions), C wins (its winners).
const std::string kDocContributions = R"([{"player_id":1,"amount":50},{"player_id":2,"amount":30}])";
const std::string kCarolWins        = R"([{"player_id":3,"share":1}])";

// Appendix F §F.2: pot 80, A put in 50, B put in 30, C wins, rake 3; the game server reports C's net
// as `carolNet` and the rake as `reportedRake`.
HandSettlement docExample(const Amount carolNet = 77, const Amount reportedRake = 3) noexcept
{
  return hand("h1",
              "[" + potJson(3, kDocContributions, kCarolWins) + "]",
              R"([{"player_id":1,"net":-50},{"player_id":2,"net":-30},{"player_id":3,"net":)" + std::to_string(carolNet) + "}]",
              reportedRake);
}

// Player `p`'s net in an allocation, or a failed expectation and 0 when the allocation moves none
// of `p`'s chips.
Amount netOf(const HandAllocation& allocation, const std::uint64_t p) noexcept
{
  for (const auto& n : allocation.nets())
  {
    if (n.player_id().value() == p)
    {
      return n.net().value();
    }
  }
  ADD_FAILURE() << "no net for player " << p;
  return 0;
}

PotContribution contribution(const std::uint64_t p, const Amount amount) noexcept
{
  return test::make<PotContributionValidator>({
    .player_id = test::strong<ledger_api::PlayerId>(p),
    .amount    = test::strong<PositiveCents>(amount),
  });
}

PotWinner winner(const std::uint64_t p, const std::uint32_t share) noexcept
{
  return test::make<PotWinnerValidator>({
    .player_id = test::strong<ledger_api::PlayerId>(p),
    .share     = test::strong<ledger_api::PotShare>(share),
  });
}

} // namespace

TEST(HandAllocation, DocExampleIsPairwiseAndExact)
{
  const auto r = allocateHand(docExample());
  ASSERT_TRUE(r.ok()) << r.error;
  const HandAllocation& a = *r.value;
  // Rake 3 split 1.875 / 1.125 → largest remainder gives the odd chip to A.
  using Edge = std::pair<std::uint64_t, std::optional<std::uint64_t>>;
  std::map<Edge, Amount> edges;
  for (const auto& e : a.edges())
  {
    edges.try_emplace(Edge{e.from_player_id().value(), test::plain(e.to_player_id())}, 0).first->second += e.amount().value();
  }
  EXPECT_EQ(test::countOf(edges, Edge{alice, std::nullopt}), 2);
  EXPECT_EQ(test::countOf(edges, Edge{bob, std::nullopt}), 1);
  EXPECT_EQ(test::countOf(edges, Edge{alice, carol}), 48);
  EXPECT_EQ(test::countOf(edges, Edge{bob, carol}), 29);
  EXPECT_EQ(netOf(a, alice), -50);
  EXPECT_EQ(netOf(a, bob), -30);
  EXPECT_EQ(netOf(a, carol), 77);
  EXPECT_EQ(a.rake().value(), 3);
}

TEST(HandAllocation, SidePotsAreAllocatedSeparately)
{
  // A all-in 20; B and C 50 each. A wins the main pot (rake 3), B wins the side pot.
  const auto r = allocateHand(
    hand("h2",
         "[" + potJson(3, R"([{"player_id":1,"amount":20},{"player_id":2,"amount":20},{"player_id":3,"amount":20}])", R"([{"player_id":1,"share":1}])") + "," +
           potJson(0, R"([{"player_id":2,"amount":30},{"player_id":3,"amount":30}])", R"([{"player_id":2,"share":1}])") + "]"));
  ASSERT_TRUE(r.ok()) << r.error;
  EXPECT_EQ(netOf(*r.value, alice), 37);
  EXPECT_EQ(netOf(*r.value, bob), 10);
  EXPECT_EQ(netOf(*r.value, carol), -50);
  for (const auto& e : r.value->edges())
  {
    const auto to = test::plain(e.to_player_id());
    if (to == bob)
    {
      EXPECT_EQ(e.pot(), 1u) << "bob only wins from the side pot";
    }
    EXPECT_NE(to, std::optional<std::uint64_t>(e.from_player_id().value())) << "no self transfers";
  }
}

TEST(HandAllocation, SplitPotIsDeterministic)
{
  const auto h = hand(
    "h3", "[" + potJson(1, R"([{"player_id":1,"amount":50},{"player_id":2,"amount":50}])", R"([{"player_id":1,"share":1},{"player_id":2,"share":1}])") + "]");
  const auto r1 = allocateHand(h);
  const auto r2 = allocateHand(h);
  ASSERT_TRUE(r1.ok());
  ASSERT_TRUE(r2.ok());
  ASSERT_EQ(r1.value->edges().size(), r2.value->edges().size());
  for (std::uint64_t i = 0; i < r1.value->edges().size(); ++i)
  {
    const auto* const e1 = test::modelAt(r1.value->edges(), i);
    const auto* const e2 = test::modelAt(r2.value->edges(), i);
    ASSERT_TRUE(e1 && e2);
    EXPECT_EQ(e1->amount().value(), e2->amount().value());
  }
  EXPECT_EQ(netOf(*r1.value, alice) + netOf(*r1.value, bob), -1);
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
  std::mt19937 rng(7);
  for (std::uint32_t iter = 0; iter < 2000; ++iter)
  {
    const std::uint32_t potCount = rng() % 3 + 1;
    std::vector<Pot> pots;
    Amount rake = 0;
    for (std::uint32_t p = 0; p < potCount; ++p)
    {
      const std::uint32_t n = rng() % 6 + 2;
      std::vector<PotContribution> contributions;
      Amount total = 0;
      for (std::uint32_t i = 0; i < n; ++i)
      {
        const Amount c = static_cast<Amount>(rng() % 1000) + 1;
        contributions.push_back(contribution(i + 1, c));
        total += c;
      }
      const std::uint32_t w = rng() % 3 + 1;
      std::map<std::uint64_t, std::uint32_t> shares; // by player; a player drawn twice keeps the first share
      for (std::uint32_t i = 0; i < w; ++i)
      {
        const std::uint64_t who   = rng() % 9 + 1;
        const std::uint32_t share = rng() % 3 + 1;
        shares.try_emplace(who, share);
      }
      std::vector<PotWinner> winners;
      for (const auto& [who, share] : shares)
      {
        winners.push_back(winner(who, share));
      }
      const Amount potRake = static_cast<Amount>(rng() % static_cast<std::uint64_t>(total / 10 + 1));
      rake += potRake;
      pots.push_back(test::make<PotValidator>({
        .rake          = test::strong<ledger_api::CentsOrZero>(potRake),
        .contributions = contributions,
        .winners       = winners,
      }));
    }
    const auto r = allocateHand(test::make<HandSettlementValidator>({
      .table_id      = test::strong<RefId>("t1"),
      .hand_id       = test::strong<RefId>("h" + std::to_string(iter)),
      .money_config  = kEur,
      .pots          = pots,
      .reported_nets = {},
      .reported_rake = test::strong<ledger_api::CentsOrZero>(0),
      .rake_shards   = 16,
      .reason_id     = UpdateBalanceReason::WinLoss,
    }));
    ASSERT_TRUE(r.ok()) << r.error;
    Amount netSum = 0;
    for (const auto& n : r.value->nets())
    {
      netSum += n.net().value();
    }
    EXPECT_EQ(netSum, -rake);
    Amount rakeEdges = 0;
    for (const auto& e : r.value->edges())
    {
      EXPECT_GT(e.amount().value(), 0);
      if (!e.to_player_id())
      {
        rakeEdges += e.amount().value();
      }
    }
    EXPECT_EQ(rakeEdges, rake);
  }
}

TEST(Poker, CashGameRoundTrip)
{
  MemoryLedger m;
  seat(m, alice, 100);
  seat(m, bob, 100);
  seat(m, carol, 100);
  EXPECT_EQ(m.available(alice), 0);

  const auto spec = handSettled(docExample());
  ASSERT_TRUE(spec.ok()) << spec.error;
  const auto out = m.ledger.post(*spec.value);
  ASSERT_EQ(out.result(), PostingResult::Posted) << test::words(out);
  EXPECT_EQ(m.balance(inPlayAccount(alice)), 50);
  EXPECT_EQ(m.balance(inPlayAccount(bob)), 70);
  EXPECT_EQ(m.balance(inPlayAccount(carol)), 177);
  EXPECT_EQ(m.balance(templates::houseRakeAccount(kEur, templates::shardOf(test::strong<RefId>("h1"), 16))), 3);

  // The journal entry records who paid whom, per pot, and links table and hand; then each raked
  // player's rake points (exact here: rake x 10^6), which carry no pot.
  const auto e = m.journalEntry(out);
  ASSERT_TRUE(e);
  ASSERT_EQ(e->transfers().size(), 6u);
  for (std::uint64_t i = 0; i < 4; ++i)
  {
    const auto* const t = test::modelAt(e->transfers(), i);
    ASSERT_TRUE(t);
    EXPECT_EQ(test::plain(t->group_ref()), "0");
  }
  for (std::uint64_t i = 4; i < 6; ++i)
  {
    const auto* const t = test::modelAt(e->transfers(), i);
    ASSERT_TRUE(t);
    EXPECT_EQ(test::plain(t->group_ref()), std::nullopt);
  }
  const auto pointsMoneyConfig = rakePointsMoneyConfig(kEur);
  ASSERT_TRUE(pointsMoneyConfig);
  Amount issued = 0;
  for (const std::uint64_t p : {alice, bob, carol})
  {
    issued += m.balance(templates::playerRakePointsAccount(test::strong<ledger_api::PlayerId>(p), *pointsMoneyConfig));
  }
  EXPECT_EQ(issued, 3 * kRakePointsPerMinor);
  EXPECT_EQ(m.journalEntriesByLink(templates::gameRoundLink(test::strong<RefId>("h1"))).size(), 1u);
  EXPECT_EQ(m.ledger.post(*spec.value).result(), PostingResult::AlreadyPosted) << "a resent hand result posts nothing";

  ASSERT_EQ(m.ledger
              .post(cashedOut(test::request<PokerCashedOutValidator>(
                R"({"player_id":3,"idempotency_key":"co:C","reason_id":15,"table_id":"t1","money_config":{"money_type_id":1,"currency_id":978}})")))
              .result(),
            PostingResult::Posted);
  EXPECT_EQ(m.available(carol), 177);
  EXPECT_EQ(test::statusOf(m.account(inPlayAccount(carol))), AccountStatus::Closed);
  const auto report = m.reconcile();
  EXPECT_TRUE(ledger::isClean(report)) << test::describe(report);
}

TEST(Poker, SettlementRejectedWhenGameServerDisagrees)
{
  EXPECT_FALSE(handSettled(docExample(78)).ok());
  EXPECT_FALSE(handSettled(docExample(77, 2)).ok());
}

TEST(Poker, HandCantMoveChipsThePlayerDoesntHave)
{
  MemoryLedger m;
  seat(m, alice, 10); // only 10 on the table, but the hand says 50
  seat(m, bob, 100);
  seat(m, carol, 100);
  EXPECT_EQ(m.ledger.post(handSettled(docExample())).result(), PostingResult::InsufficientFunds);
}

TEST(Poker, WaitlistToSeatAndRestore)
{
  MemoryLedger m;
  m.fund(alice, 100);
  ASSERT_EQ(m.ledger
              .post(waitlistReserved(test::request<PokerWaitlistReservedValidator>(
                R"({"player_id":1,"idempotency_key":"wr","waitlist_entry_id":"w1","funds":{"money_type_id":1,"currency_id":978,"amount":60}})")))
              .result(),
            PostingResult::Posted);
  EXPECT_EQ(m.available(alice), 40);
  ASSERT_EQ(m.ledger
              .post(boughtIn(
                test::strong<ledger_api::PlayerId>(alice), kEur, test::strong<RefId>("w1"), test::strong<RefId>("t9"), test::strong<IdempotencyKey>("seat")))
              .result(),
            PostingResult::Posted);
  EXPECT_EQ(m.balance(inPlayAccount(alice, "t9")), 60);
  EXPECT_EQ(test::statusOf(m.account(templates::playerInWaitlistAccount(test::strong<ledger_api::PlayerId>(alice), kEur, test::strong<RefId>("w1")))),
            AccountStatus::Closed);

  // Game server crash: the API restart returns hanging chips, once per restore run.
  ASSERT_EQ(m.ledger.post(restored(restoreOf(alice, "t9", "run-1"))).result(), PostingResult::Posted);
  EXPECT_EQ(m.available(alice), 100);
  EXPECT_EQ(m.ledger.post(restored(restoreOf(alice, "t9", "run-1"))).result(), PostingResult::AlreadyPosted);
  EXPECT_EQ(m.ledger.post(restored(restoreOf(alice, "t9", "run-2"))).result(), PostingResult::PreconditionFailed) << "already closed";
}

TEST(Poker, WaitlistReturn)
{
  MemoryLedger m;
  m.fund(alice, 100);
  ASSERT_EQ(m.ledger
              .post(waitlistReserved(test::request<PokerWaitlistReservedValidator>(
                R"({"player_id":1,"idempotency_key":"wr","waitlist_entry_id":"w2","funds":{"money_type_id":1,"currency_id":978,"amount":30}})")))
              .result(),
            PostingResult::Posted);
  ASSERT_EQ(m.ledger
              .post(waitlistReturned(test::request<PokerWaitlistReturnedValidator>(
                R"({"player_id":1,"idempotency_key":"wret","money_config":{"money_type_id":1,"currency_id":978},"waitlist_entry_id":"w2"})")))
              .result(),
            PostingResult::Posted);
  EXPECT_EQ(m.available(alice), 100);
}
