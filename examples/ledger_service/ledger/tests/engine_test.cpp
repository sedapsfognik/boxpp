#include "ledger/core/errors.h"
#include "test_support.h"

#include <random>
#include <thread>

#include <gtest/gtest.h>

using namespace ledger;
using namespace ledger::chart;
using ledger::test::kEur;
using ledger::test::kUsd;
using ledger::test::MemoryLedger;

namespace
{

AccountKey avail(OwnerId p, Unit u = kEur)
{
  return playerKey(acct::PlayerAvailable, p, u);
}

JournalEntrySpec p2p(OwnerId from, OwnerId to, Amount amount, std::optional<std::string> key = std::nullopt)
{
  JournalEntrySpec s = templates::makeSpec(tpl::P2PTransfer, test::meta());
  s.idempotencyKey   = std::move(key);
  s.transfers.push_back(TransferSpec{ avail(from), avail(to), amount, std::nullopt });
  return s;
}

} // namespace

TEST(Engine, PostsTransfersAndDerivesPostings)
{
  MemoryLedger m;
  m.fund(1, 100);
  auto spec  = p2p(1, 2, 30, "t1");
  spec.links = { Link{ link::GameRound, "r1" } };
  auto out   = m.ledger.post(spec);
  ASSERT_EQ(out.result, PostResult::Posted) << out.message;
  EXPECT_EQ(m.available(1), 70);
  EXPECT_EQ(m.available(2), 30);
  EXPECT_EQ(out.balances.at(avail(1)), 70);
  ASSERT_EQ(out.transfers.size(), 1u);

  auto e = m.ledger.entry(out.entryId);
  ASSERT_TRUE(e);
  EXPECT_EQ(e->templ, tpl::v1(tpl::P2PTransfer));
  EXPECT_EQ(e->idempotencyKey, "t1");
  ASSERT_EQ(e->links.size(), 1u);
  ASSERT_EQ(e->transfers.size(), 1u);
  ASSERT_EQ(e->postings.size(), 2u);
  EXPECT_EQ(e->postings[0].amount, -30);
  EXPECT_EQ(e->postings[0].balanceAfter, 70);
  EXPECT_EQ(e->postings[0].seq, 2u); // seq 1 was the funding
  EXPECT_EQ(e->postings[1].amount, 30);
  EXPECT_EQ(e->postings[1].seq, 1u);
  EXPECT_EQ(m.ledger.entriesByLink(Link{ link::GameRound, "r1" }).size(), 1u);
  EXPECT_TRUE(m.reconcile().clean());
}

TEST(Engine, InsufficientFundsWritesNothing)
{
  MemoryLedger m;
  m.fund(1, 10);
  auto out = m.ledger.post(p2p(1, 2, 11, "t"));
  EXPECT_EQ(out.result, PostResult::InsufficientFunds);
  EXPECT_EQ(m.available(1), 10);
  EXPECT_FALSE(m.ledger.account(avail(2))) << "lazily created account rolled back";
  EXPECT_FALSE(m.ledger.entry(2)) << "only the funding entry exists";
  // The key is free again: a later valid request with it succeeds.
  m.fund(1, 5);
  EXPECT_EQ(m.ledger.post(p2p(1, 2, 11, "t")).result, PostResult::Posted);
}

TEST(Engine, IdempotencyReturnsTheOriginalEntry)
{
  MemoryLedger m;
  m.fund(1, 100);
  auto first = m.ledger.post(p2p(1, 2, 30, "same"));
  auto again = m.ledger.post(p2p(1, 2, 30, "same"));
  EXPECT_EQ(again.result, PostResult::AlreadyPosted);
  EXPECT_EQ(again.entryId, first.entryId);
  EXPECT_EQ(m.available(1), 70) << "posted once";

  auto conflict = m.ledger.post(p2p(1, 2, 31, "same"));
  EXPECT_EQ(conflict.result, PostResult::IdempotencyConflict);
  EXPECT_EQ(conflict.entryId, first.entryId);
  EXPECT_EQ(m.available(1), 70);
}

TEST(Engine, NegativeAllowedOnlyWhereTheTypeSaysSo)
{
  MemoryLedger m;
  // house_bonus_expense may go negative (it is the source of promo money).
  auto out = m.ledger.post(templates::promo::credit(test::meta(), 1, kEur, "welcome", 50, "p1"));
  ASSERT_EQ(out.result, PostResult::Posted) << out.message;
  EXPECT_EQ(m.ledger.balanceOf(houseKey(acct::HouseBonusExpense, kEur, "welcome")), -50);
}

TEST(Engine, ClosedAccountsRejectPostings)
{
  MemoryLedger m;
  m.fund(1, 10);
  m.fund(2, 1);
  ASSERT_EQ(m.ledger.post(p2p(2, 1, 1)).result, PostResult::Posted);
  EXPECT_EQ(m.ledger.closeAccount(avail(2)), PostResult::Posted);
  EXPECT_EQ(m.ledger.closeAccount(avail(2)), PostResult::AlreadyPosted) << "idempotent";
  EXPECT_EQ(m.ledger.closeAccount(avail(1)), PostResult::PreconditionFailed) << "balance not 0";
  EXPECT_EQ(m.ledger.post(p2p(1, 2, 5)).result, PostResult::AccountClosed);
  EXPECT_EQ(m.available(1), 11);
}

TEST(Engine, CloseAfterRequiresZeroBalance)
{
  MemoryLedger m;
  m.fund(1, 10);
  auto spec       = p2p(1, 2, 4);
  spec.closeAfter = { avail(1) };
  EXPECT_EQ(m.ledger.post(spec).result, PostResult::PreconditionFailed);
  spec.transfers[0].amount = 10;
  ASSERT_EQ(m.ledger.post(spec).result, PostResult::Posted);
  EXPECT_FALSE(m.ledger.account(avail(1))->open);
}

TEST(Engine, PlannerDecidesOnLockedBalances)
{
  MemoryLedger m;
  m.fund(1, 40);
  // Move half of whatever player 1 has.
  JournalEntrySpec s = templates::makeSpec(tpl::P2PTransfer, test::meta());
  s.reads            = { avail(1), avail(2) };
  s.planner          = [](const BalanceView& v)
  {
    Plan p;
    p.transfers.push_back(TransferSpec{ avail(1), avail(2), v.balance(avail(1)) / 2, std::nullopt });
    p.transfers.push_back(TransferSpec{ avail(2), avail(1), 0, std::nullopt }); // dropped
    return p;
  };
  auto out = m.ledger.post(s);
  ASSERT_EQ(out.result, PostResult::Posted) << out.message;
  EXPECT_EQ(m.available(1), 20);
  EXPECT_EQ(out.transfers.size(), 1u);
}

TEST(Engine, PlannerRejectionsAndMisuse)
{
  MemoryLedger m;
  m.fund(1, 40);
  JournalEntrySpec s = templates::makeSpec(tpl::P2PTransfer, test::meta());
  s.reads            = { avail(1) };
  s.planner          = [](const BalanceView&)
  {
    return Plan::rejected("not today");
  };
  auto out = m.ledger.post(s);
  EXPECT_EQ(out.result, PostResult::PreconditionFailed);
  EXPECT_EQ(out.message, "not today");

  s.planner = [](const BalanceView& v)
  {
    v.balance(avail(3)); // not declared → not locked
    return Plan{};
  };
  EXPECT_EQ(m.ledger.post(s).result, PostResult::Invalid);

  s.planner = [](const BalanceView&)
  {
    Plan p;
    p.transfers.push_back(TransferSpec{ avail(1), avail(9), 1, std::nullopt }); // undeclared target
    return p;
  };
  EXPECT_EQ(m.ledger.post(s).result, PostResult::Invalid);

  s.planner = [](const BalanceView&)
  {
    return Plan{};
  };
  const auto none = m.ledger.post(s);
  EXPECT_EQ(none.result, PostResult::NothingToPost) << "a planner that moves nothing is not an error";
  EXPECT_EQ(none.entryId, 0u);
  EXPECT_EQ(m.available(1), 40);
}

TEST(Engine, ReversalMirrorsOnceAndOnlyOnce)
{
  MemoryLedger m;
  m.fund(1, 100);
  auto out = m.ledger.post(p2p(1, 2, 30, "x"));
  auto rev = m.ledger.reverse(out.entryId, 99, "test");
  ASSERT_EQ(rev.result, PostResult::Posted) << rev.message;
  EXPECT_EQ(m.available(1), 100);
  EXPECT_EQ(m.available(2), 0);
  auto e = m.ledger.entry(rev.entryId);
  EXPECT_EQ(e->reverses, out.entryId);
  EXPECT_EQ(e->reason, 99u);

  auto again = m.ledger.reverse(out.entryId, 99, "test");
  EXPECT_EQ(again.result, PostResult::AlreadyPosted);
  EXPECT_EQ(again.entryId, rev.entryId);
  EXPECT_EQ(m.ledger.reverse(rev.entryId, 99, "test").result, PostResult::Invalid) << "no reversal of a reversal";
  EXPECT_EQ(m.ledger.reverse(12345, 99, "test").result, PostResult::Invalid);
  EXPECT_TRUE(m.reconcile().clean());
}

TEST(Engine, ReversalFailsWhenTheMoneyIsGone)
{
  MemoryLedger m;
  m.fund(1, 100);
  auto out = m.ledger.post(p2p(1, 2, 30));
  ASSERT_EQ(m.ledger.post(p2p(2, 3, 30)).result, PostResult::Posted);
  EXPECT_EQ(m.ledger.reverse(out.entryId, 99, "test").result, PostResult::InsufficientFunds);
}

TEST(Engine, MultiUnitEntryBalancesPerUnit)
{
  MemoryLedger m;
  m.fund(1, 100, kEur);
  m.fund(1, 100, kUsd);
  JournalEntrySpec s = templates::makeSpec(tpl::P2PTransfer, test::meta());
  s.transfers.push_back(TransferSpec{ avail(1, kEur), avail(2, kEur), 10, std::nullopt });
  s.transfers.push_back(TransferSpec{ avail(1, kUsd), avail(2, kUsd), 20, std::nullopt });
  ASSERT_EQ(m.ledger.post(s).result, PostResult::Posted);
  EXPECT_EQ(m.available(2, kUsd), 20);
  EXPECT_TRUE(m.reconcile().clean());
}

TEST(Engine, RetriesDeadlocksThenGivesUp)
{
  MemoryLedger m;
  m.fund(1, 100);
  m.storage->injectRetryableFailures(2);
  EXPECT_EQ(m.ledger.post(p2p(1, 2, 1)).result, PostResult::Posted);
  m.storage->injectRetryableFailures(10);
  EXPECT_EQ(m.ledger.post(p2p(1, 2, 1)).result, PostResult::Unavailable); // no throw: nothing posted
  EXPECT_EQ(m.available(2), 1);
}

TEST(Engine, PostInTransactionLeavesCommitToTheCaller)
{
  MemoryLedger m;
  m.fund(1, 100);
  {
    auto tx = m.storage->begin();
    ASSERT_EQ(m.ledger.postInTransaction(*tx, p2p(1, 2, 10)).result, PostResult::Posted);
    tx->rollback();
  }
  EXPECT_EQ(m.available(2), 0);
  {
    auto tx = m.storage->begin();
    ASSERT_EQ(m.ledger.postInTransaction(*tx, p2p(1, 2, 10)).result, PostResult::Posted);
    ASSERT_EQ(m.ledger.postInTransaction(*tx, p2p(2, 3, 4)).result, PostResult::Posted);
    tx->commit();
  }
  EXPECT_EQ(m.available(2), 6);
  EXPECT_EQ(m.available(3), 4);
}

TEST(Engine, BalancesOfOwner)
{
  MemoryLedger m;
  m.fund(1, 100);
  m.fund(1, 7, kUsd);
  ASSERT_EQ(m.ledger.post(templates::poker::buyIn(test::meta(), 1, kEur, "t1", 40, "b")).result, PostResult::Posted);
  auto all = m.ledger.balancesOf(owner::Player, 1);
  EXPECT_EQ(all.size(), 3u);
  auto eur = m.ledger.balancesOf(owner::Player, 1, kEur);
  ASSERT_EQ(eur.size(), 2u);
  Amount total = 0;
  for (const auto& b : eur)
    total += b.balance;
  EXPECT_EQ(total, 100);
}

// The engine is game-agnostic: a new game only needs catalog data and its own templates.
TEST(Engine, NewGameNeedsOnlyCatalogData)
{
  auto catalog                       = standardCatalog();
  const AccountTypeId kBlackjackSeat = 300, kDealerBank = 301;
  const RefKindId kSeat = 300;
  catalog->addRefKind({ kSeat, "blackjack_seat" });
  catalog->addAccountType({ kBlackjackSeat, "blackjack_seat", owner::Player, kSeat, false, "Chips at a blackjack seat" });
  catalog->addAccountType({ kDealerBank, "blackjack_dealer_bank", owner::House, std::nullopt, true, "House bank" });
  TemplateDef settle;
  settle.ref   = { 300, 1 };
  settle.code  = "blackjack_settle";
  settle.flows = { { kBlackjackSeat, kDealerBank }, { kDealerBank, kBlackjackSeat } };
  catalog->addTemplate(settle);
  TemplateDef sit;
  sit.ref   = { 301, 1 };
  sit.code  = "blackjack_sit";
  sit.flows = { { acct::PlayerAvailable, kBlackjackSeat } };
  catalog->addTemplate(sit);

  auto storage = std::make_shared<MemoryStorage>();
  Ledger ledger(catalog, storage);
  JournalEntrySpec fund = templates::makeSpec(tpl::OpeningBalance, test::meta());
  fund.transfers.push_back(TransferSpec{ houseKey(acct::MigrationOpening, kEur), avail(1), 100, std::nullopt });
  ASSERT_EQ(ledger.post(fund).result, PostResult::Posted);

  AccountKey seat = playerKey(kBlackjackSeat, 1, kEur, "shoe-7:seat-2");
  JournalEntrySpec s1;
  s1.templ   = { 301, 1 };
  s1.service = "blackjack";
  s1.transfers.push_back(TransferSpec{ avail(1), seat, 50, std::nullopt });
  ASSERT_EQ(ledger.post(s1).result, PostResult::Posted);

  // The split hand is a group ref, the round is a generic game_round link.
  JournalEntrySpec s2;
  s2.templ   = { 300, 1 };
  s2.service = "blackjack";
  s2.links   = { Link{ link::GameRound, "bj-round-1" } };
  s2.transfers.push_back(TransferSpec{ seat, houseKey(kDealerBank, kEur), 10, std::string("split-1") });
  s2.transfers.push_back(TransferSpec{ houseKey(kDealerBank, kEur), seat, 20, std::string("split-2") });
  ASSERT_EQ(ledger.post(s2).result, PostResult::Posted);
  EXPECT_EQ(ledger.balanceOf(seat), 60);

  Reconciler r(*catalog, *storage);
  EXPECT_TRUE(r.run().clean());
}

TEST(Engine, ConcurrentTransfersConserveMoney)
{
  MemoryLedger m;
  const int players = 6;
  for (int p = 1; p <= players; ++p)
    m.fund(p, 1000);
  std::vector<std::thread> threads;
  std::atomic<int> posted{ 0 };
  for (int t = 0; t < 8; ++t)
  {
    threads.emplace_back(
      [&, t]
      {
        std::mt19937 rng(t);
        for (int i = 0; i < 500; ++i)
        {
          OwnerId a = rng() % players + 1, b = rng() % players + 1;
          if (a == b)
            continue;
          if (m.ledger.post(p2p(a, b, rng() % 50 + 1)).result == PostResult::Posted)
            ++posted;
        }
      });
  }
  for (auto& th : threads)
    th.join();
  Amount total = 0;
  for (int p = 1; p <= players; ++p)
    total += m.available(p);
  EXPECT_EQ(total, players * 1000);
  EXPECT_GT(posted.load(), 1000);
  auto report = m.reconcile();
  EXPECT_TRUE(report.clean()) << test::describe(report);
}
