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
  return playerKey(AccountType::PlayerAvailable, p, u);
}

JournalEntrySpec p2p(OwnerId from, OwnerId to, Amount amount, std::optional<std::string> key = std::nullopt)
{
  JournalEntrySpec s = templates::makeSpec(JournalTemplate::P2pTransferred, test::meta());
  s.idempotencyKey   = std::move(key);
  s.transfers.push_back(TransferSpec{avail(from), avail(to), amount, std::nullopt});
  return s;
}

} // namespace

TEST(Engine, PostsTransfersAndDerivesPostings)
{
  MemoryLedger m;
  m.fund(1, 100);
  auto spec  = p2p(1, 2, 30, "t1");
  spec.links = {Link{LinkType::GameRound, "r1"}};
  auto out   = m.ledger.post(spec);
  ASSERT_EQ(out.result, PostingResult::Posted) << out.message;
  EXPECT_EQ(m.available(1), 70);
  EXPECT_EQ(m.available(2), 30);
  EXPECT_EQ(test::valueOf(out.balances, avail(1)), 70);
  ASSERT_EQ(out.transfers.size(), 1u);

  const auto e = m.entry(out.entryId);
  ASSERT_TRUE(e);
  EXPECT_EQ(test::templOf(*e), v1(JournalTemplate::P2pTransferred));
  EXPECT_EQ(test::plain(e->idempotency_key()), "t1");
  ASSERT_EQ(e->links().size(), 1u);
  ASSERT_EQ(e->transfers().size(), 1u);
  ASSERT_EQ(e->postings().size(), 2u);
  const auto* const debit  = test::modelAt(e->postings(), 0);
  const auto* const credit = test::modelAt(e->postings(), 1);
  ASSERT_TRUE(debit && credit);
  EXPECT_EQ(debit->amount().value(), -30);
  EXPECT_EQ(debit->balance_after().value(), 70);
  EXPECT_EQ(debit->seq().value(), 2u); // seq 1 was the funding
  EXPECT_EQ(credit->amount().value(), 30);
  EXPECT_EQ(credit->seq().value(), 1u);
  EXPECT_EQ(m.entriesByLink(Link{LinkType::GameRound, "r1"}).size(), 1u);
  EXPECT_TRUE(m.reconcile().clean());
}

TEST(Engine, InsufficientFundsWritesNothing)
{
  MemoryLedger m;
  m.fund(1, 10);
  auto out = m.ledger.post(p2p(1, 2, 11, "t"));
  EXPECT_EQ(out.result, PostingResult::InsufficientFunds);
  EXPECT_EQ(m.available(1), 10);
  EXPECT_FALSE(m.account(avail(2))) << "lazily created account rolled back";
  EXPECT_FALSE(m.entry(2)) << "only the funding entry exists";
  // The key is free again: a later valid request with it succeeds.
  m.fund(1, 5);
  EXPECT_EQ(m.ledger.post(p2p(1, 2, 11, "t")).result, PostingResult::Posted);
}

TEST(Engine, IdempotencyReturnsTheOriginalEntry)
{
  MemoryLedger m;
  m.fund(1, 100);
  auto first = m.ledger.post(p2p(1, 2, 30, "same"));
  auto again = m.ledger.post(p2p(1, 2, 30, "same"));
  EXPECT_EQ(again.result, PostingResult::AlreadyPosted);
  EXPECT_EQ(again.entryId, first.entryId);
  EXPECT_EQ(m.available(1), 70) << "posted once";

  auto conflict = m.ledger.post(p2p(1, 2, 31, "same"));
  EXPECT_EQ(conflict.result, PostingResult::IdempotencyConflict);
  EXPECT_EQ(conflict.entryId, first.entryId);
  EXPECT_EQ(m.available(1), 70);
}

TEST(Engine, NegativeAllowedOnlyWhereTheTypeSaysSo)
{
  MemoryLedger m;
  // house_bonus_expense may go negative (it is the source of promo money).
  auto out = m.ledger.post(templates::promo::credited(test::meta(),
                                                      1,
                                                      "welcome",
                                                      Funds{
                                                        .unit   = kEur,
                                                        .amount = 50,
                                                      },
                                                      "p1"));
  ASSERT_EQ(out.result, PostingResult::Posted) << out.message;
  EXPECT_EQ(m.balance(houseKey(AccountType::HouseBonusExpense, kEur, "welcome")), -50);
}

TEST(Engine, ClosedAccountsRejectPostings)
{
  MemoryLedger m;
  m.fund(1, 10);
  m.fund(2, 1);
  ASSERT_EQ(m.ledger.post(p2p(2, 1, 1)).result, PostingResult::Posted);
  EXPECT_EQ(m.ledger.closeAccount(avail(2)), PostingResult::Posted);
  EXPECT_EQ(m.ledger.closeAccount(avail(2)), PostingResult::AlreadyPosted) << "idempotent";
  EXPECT_EQ(m.ledger.closeAccount(avail(1)), PostingResult::PreconditionFailed) << "balance not 0";
  EXPECT_EQ(m.ledger.post(p2p(1, 2, 5)).result, PostingResult::AccountClosed);
  EXPECT_EQ(m.available(1), 11);
}

TEST(Engine, CloseAfterRequiresZeroBalance)
{
  MemoryLedger m;
  m.fund(1, 10);
  auto spec       = p2p(1, 2, 4);
  spec.closeAfter = {avail(1)};
  EXPECT_EQ(m.ledger.post(spec).result, PostingResult::PreconditionFailed);
  auto* const transfer = boxpp::firstOf(spec.transfers);
  ASSERT_TRUE(transfer);
  transfer->amount = 10;
  ASSERT_EQ(m.ledger.post(spec).result, PostingResult::Posted);
  EXPECT_FALSE(m.account(avail(1))->open);
}

TEST(Engine, PlannerDecidesOnLockedBalances)
{
  MemoryLedger m;
  m.fund(1, 40);
  // Move half of whatever player 1 has.
  JournalEntrySpec s = templates::makeSpec(JournalTemplate::P2pTransferred, test::meta());
  s.reads            = {avail(1), avail(2)};
  s.planner          = [](const BalanceView& v)
  {
    Plan p;
    p.transfers.push_back(TransferSpec{avail(1), avail(2), v.balance(avail(1)) / 2, std::nullopt});
    p.transfers.push_back(TransferSpec{avail(2), avail(1), 0, std::nullopt}); // dropped
    return p;
  };
  auto out = m.ledger.post(s);
  ASSERT_EQ(out.result, PostingResult::Posted) << out.message;
  EXPECT_EQ(m.available(1), 20);
  EXPECT_EQ(out.transfers.size(), 1u);
}

TEST(Engine, PlannerRejectionsAndMisuse)
{
  MemoryLedger m;
  m.fund(1, 40);
  JournalEntrySpec s = templates::makeSpec(JournalTemplate::P2pTransferred, test::meta());
  s.reads            = {avail(1)};
  s.planner          = [](const BalanceView&)
  {
    return Plan::rejected("not today");
  };
  auto out = m.ledger.post(s);
  EXPECT_EQ(out.result, PostingResult::PreconditionFailed);
  EXPECT_EQ(out.message, "not today");

  s.planner = [](const BalanceView& v)
  {
    v.balance(avail(3)); // not declared → not locked
    return Plan{};
  };
  EXPECT_EQ(m.ledger.post(s).result, PostingResult::Invalid);

  s.planner = [](const BalanceView&)
  {
    Plan p;
    p.transfers.push_back(TransferSpec{avail(1), avail(9), 1, std::nullopt}); // undeclared target
    return p;
  };
  EXPECT_EQ(m.ledger.post(s).result, PostingResult::Invalid);

  s.planner = [](const BalanceView&)
  {
    return Plan{};
  };
  const auto none = m.ledger.post(s);
  EXPECT_EQ(none.result, PostingResult::NothingToPost) << "a planner that moves nothing is not an error";
  EXPECT_EQ(none.entryId, 0u);
  EXPECT_EQ(m.available(1), 40);
}

TEST(Engine, ReversalMirrorsOnceAndOnlyOnce)
{
  MemoryLedger m;
  m.fund(1, 100);
  auto out = m.ledger.post(p2p(1, 2, 30, "x"));
  auto rev = m.ledger.reverse(out.entryId, UpdateBalanceReason::ManualBalanceEdit, "test");
  ASSERT_EQ(rev.result, PostingResult::Posted) << rev.message;
  EXPECT_EQ(m.available(1), 100);
  EXPECT_EQ(m.available(2), 0);
  const auto e = m.entry(rev.entryId);
  ASSERT_TRUE(e);
  EXPECT_EQ(test::plain(e->reverses_entry_id()), out.entryId);
  EXPECT_EQ(e->reason(), UpdateBalanceReason::ManualBalanceEdit);

  auto again = m.ledger.reverse(out.entryId, UpdateBalanceReason::ManualBalanceEdit, "test");
  EXPECT_EQ(again.result, PostingResult::AlreadyPosted);
  EXPECT_EQ(again.entryId, rev.entryId);
  EXPECT_EQ(m.ledger.reverse(rev.entryId, UpdateBalanceReason::ManualBalanceEdit, "test").result, PostingResult::Invalid) << "no reversal of a reversal";
  EXPECT_EQ(m.ledger.reverse(12345, UpdateBalanceReason::ManualBalanceEdit, "test").result, PostingResult::Invalid);
  EXPECT_TRUE(m.reconcile().clean());
}

TEST(Engine, ReversalFailsWhenTheMoneyIsGone)
{
  MemoryLedger m;
  m.fund(1, 100);
  auto out = m.ledger.post(p2p(1, 2, 30));
  ASSERT_EQ(m.ledger.post(p2p(2, 3, 30)).result, PostingResult::Posted);
  EXPECT_EQ(m.ledger.reverse(out.entryId, UpdateBalanceReason::ManualBalanceEdit, "test").result, PostingResult::InsufficientFunds);
}

TEST(Engine, MultiUnitEntryBalancesPerUnit)
{
  MemoryLedger m;
  m.fund(1, 100, kEur);
  m.fund(1, 100, kUsd);
  JournalEntrySpec s = templates::makeSpec(JournalTemplate::P2pTransferred, test::meta());
  s.transfers.push_back(TransferSpec{avail(1, kEur), avail(2, kEur), 10, std::nullopt});
  s.transfers.push_back(TransferSpec{avail(1, kUsd), avail(2, kUsd), 20, std::nullopt});
  ASSERT_EQ(m.ledger.post(s).result, PostingResult::Posted);
  EXPECT_EQ(m.available(2, kUsd), 20);
  EXPECT_TRUE(m.reconcile().clean());
}

TEST(Engine, RetriesDeadlocksThenGivesUp)
{
  MemoryLedger m;
  m.fund(1, 100);
  m.storage->injectRetryableFailures(2);
  EXPECT_EQ(m.ledger.post(p2p(1, 2, 1)).result, PostingResult::Posted);
  m.storage->injectRetryableFailures(10);
  EXPECT_EQ(m.ledger.post(p2p(1, 2, 1)).result, PostingResult::Unavailable); // nothing posted
  EXPECT_EQ(m.available(2), 1);
}

TEST(Engine, PostInTransactionLeavesCommitToTheCaller)
{
  MemoryLedger m;
  m.fund(1, 100);
  {
    const auto tx = m.storage->begin();
    ASSERT_TRUE(tx.ok());
    ASSERT_EQ(m.ledger.postInTransaction(*tx.value, p2p(1, 2, 10)).result, PostingResult::Posted);
    tx.value->rollback();
  }
  EXPECT_EQ(m.available(2), 0);
  {
    const auto tx = m.storage->begin();
    ASSERT_TRUE(tx.ok());
    ASSERT_EQ(m.ledger.postInTransaction(*tx.value, p2p(1, 2, 10)).result, PostingResult::Posted);
    ASSERT_EQ(m.ledger.postInTransaction(*tx.value, p2p(2, 3, 4)).result, PostingResult::Posted);
    tx.value->commit();
  }
  EXPECT_EQ(m.available(2), 6);
  EXPECT_EQ(m.available(3), 4);
}

TEST(Engine, BalancesOfOwner)
{
  MemoryLedger m;
  m.fund(1, 100);
  m.fund(1, 7, kUsd);
  ASSERT_EQ(m.ledger
              .post(templates::poker::boughtIn(test::meta(),
                                               1,
                                               "t1",
                                               Funds{
                                                 .unit   = kEur,
                                                 .amount = 40,
                                               },
                                               "b"))
              .result,
            PostingResult::Posted);
  auto all = m.balancesOf(OwnerType::Player, 1);
  EXPECT_EQ(all.size(), 3u);
  auto eur = m.balancesOf(OwnerType::Player, 1, kEur);
  ASSERT_EQ(eur.size(), 2u);
  Amount total = 0;
  for (const auto& b : eur)
  {
    total += b.balance;
  }
  EXPECT_EQ(total, 100);
}

// The engine is game-agnostic: it knows only the catalog it is given. A catalog that gives the
// spec's values other meanings (here a seat and a dealer bank for a card game) works the same; a new
// game's own values start in the YAML enums.
TEST(Engine, WorksOnAnyCatalog)
{
  const auto catalog = std::make_shared<Catalog>();
  catalog->addOwnerType({
    .id         = OwnerType::Player,
    .code       = "player",
    .hasOwnerId = true,
  });
  catalog->addOwnerType({
    .id         = OwnerType::House,
    .code       = "house",
    .hasOwnerId = false,
  });
  catalog->addRefType({
    .id   = RefType::GameSession,
    .code = "seat",
  });
  catalog->addLinkType({
    .id   = LinkType::GameRound,
    .code = "game_round",
  });
  catalog->addAccountType({
    .id        = AccountType::PlayerAvailable,
    .code      = "cash",
    .ownerType = OwnerType::Player,
    .notes     = "Cash",
  });
  catalog->addAccountType({
    .id        = AccountType::PlayerInPlay,
    .code      = "seat",
    .ownerType = OwnerType::Player,
    .refType   = RefType::GameSession,
    .notes     = "Chips at a seat",
  });
  catalog->addAccountType({
    .id            = AccountType::HouseRake,
    .code          = "dealer_bank",
    .ownerType     = OwnerType::House,
    .allowNegative = true,
    .notes         = "House bank",
  });
  catalog->addAccountType({
    .id            = AccountType::HouseOpeningBalance,
    .code          = "opening",
    .ownerType     = OwnerType::House,
    .allowNegative = true,
    .notes         = "Opening",
  });
  catalog->addTemplate({
    .ref   = v1(JournalTemplate::BalanceOpened),
    .code  = "fund",
    .flows = {{AccountType::HouseOpeningBalance, AccountType::PlayerAvailable}},
  });
  catalog->addTemplate({
    .ref   = v1(JournalTemplate::PokerBoughtIn),
    .code  = "sit",
    .flows = {{AccountType::PlayerAvailable, AccountType::PlayerInPlay}},
  });
  catalog->addTemplate({
    .ref   = v1(JournalTemplate::PokerHandSettled),
    .code  = "settle",
    .flows = {{AccountType::PlayerInPlay, AccountType::HouseRake}, {AccountType::HouseRake, AccountType::PlayerInPlay}},
  });
  ASSERT_TRUE(catalog->ok()) << test::firstError(*catalog);

  const auto storage = std::make_shared<MemoryStorage>();
  Ledger ledger(catalog, storage);
  const AccountKey seat = playerKey(AccountType::PlayerInPlay, 1, kEur, "shoe-7:seat-2");
  const AccountKey bank = houseKey(AccountType::HouseRake, kEur);
  ASSERT_EQ(ledger
              .post(templates::spec(JournalTemplate::BalanceOpened,
                                    test::meta(),
                                    {.transfers = {TransferSpec{
                                       .from   = houseKey(AccountType::HouseOpeningBalance, kEur),
                                       .to     = avail(1),
                                       .amount = 100,
                                     }}}))
              .result,
            PostingResult::Posted);
  ASSERT_EQ(ledger
              .post(templates::spec(JournalTemplate::PokerBoughtIn,
                                    test::meta(),
                                    {.transfers = {TransferSpec{
                                       .from   = avail(1),
                                       .to     = seat,
                                       .amount = 50,
                                     }}}))
              .result,
            PostingResult::Posted);
  // The split hand is a group ref, the round is a generic game_round link.
  const auto settled = ledger.post(templates::spec(JournalTemplate::PokerHandSettled,
                                                   test::meta(),
                                                   {
                                                     .links     = {Link{
                                                           .type = LinkType::GameRound,
                                                           .ref  = "bj-round-1",
                                                     }},
                                                     .transfers = {TransferSpec{
                                                                     .from     = seat,
                                                                     .to       = bank,
                                                                     .amount   = 10,
                                                                     .groupRef = "split-1",
                                                                   },
                                                                   TransferSpec{
                                                                     .from     = bank,
                                                                     .to       = seat,
                                                                     .amount   = 20,
                                                                     .groupRef = "split-2",
                                                                   }},
                                                   }));
  ASSERT_EQ(settled.result, PostingResult::Posted) << settled.message;
  EXPECT_EQ(test::Reads{ledger}.balance(seat), 60);

  Reconciler r(*catalog, *storage);
  EXPECT_TRUE(r.run().clean());
}

TEST(Engine, ConcurrentTransfersConserveMoney)
{
  MemoryLedger m;
  const int players = 6;
  for (int p = 1; p <= players; ++p)
  {
    m.fund(p, 1000);
  }
  std::vector<std::thread> threads;
  std::atomic<int> posted{0};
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
          {
            continue;
          }
          if (m.ledger.post(p2p(a, b, rng() % 50 + 1)).result == PostingResult::Posted)
          {
            ++posted;
          }
        }
      });
  }
  for (auto& th : threads)
  {
    th.join();
  }
  Amount total = 0;
  for (int p = 1; p <= players; ++p)
  {
    total += m.available(p);
  }
  EXPECT_EQ(total, players * 1000);
  EXPECT_GT(posted.load(), 1000);
  auto report = m.reconcile();
  EXPECT_TRUE(report.clean()) << test::describe(report);
}
