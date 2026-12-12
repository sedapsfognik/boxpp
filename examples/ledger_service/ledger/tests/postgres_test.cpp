// Tests against a real PostgreSQL. Each test gets a fresh database with the service's migrations
// (db/ledger/migrations) applied. Skipped when PostgreSQL is unreachable or LEDGER_TEST_POSTGRES=0.

#include "ledger/core/errors.h"
#include "scenario.h"

#include <atomic>
#include <random>
#include <thread>

#include <gtest/gtest.h>

using namespace ledger;
using namespace ledger::chart;
using ledger::test::kEur;

namespace
{

class PostgresLedgerTest : public ::testing::Test
{
protected:
  void SetUp() override
  {
    if (!test::postgresEnabled())
    {
      GTEST_SKIP() << "LEDGER_TEST_POSTGRES=0";
    }
    auto created = test::PostgresTestDb::create();
    if (!created.db)
    {
      // In the image's tester stage the database is required: a skip there would pass the build untested.
      if (test::postgresRequired())
      {
        FAIL() << "PostgreSQL required (LEDGER_TEST_POSTGRES_REQUIRED=1) but not available: " << created.unavailable;
      }
      GTEST_SKIP() << "PostgreSQL not available: " << created.unavailable;
    }
    db_ = std::move(created.db);
    ASSERT_FALSE(db_->failure()) << db_->failure()->message;
    catalog_ = standardCatalog();
    storage_ = db_->storage();
    ledger_  = std::make_unique<Ledger>(catalog_, storage_, LedgerOptions{.maxRetries = 20});
  }

  test::Reads reads() const
  {
    return test::Reads{*ledger_};
  }

  AccountKey avail(OwnerId p)
  {
    return playerKey(AccountType::PlayerAvailable, p, kEur);
  }

  void fund(OwnerId p, Amount amount)
  {
    auto out = ledger_->post(templates::balance::opened(test::meta(),
                                                        avail(p),
                                                        Funds{
                                                          .unit   = avail(p).unit,
                                                          .amount = amount,
                                                        }));
    ASSERT_EQ(out.result, PostingResult::Posted) << out.message;
  }

  JournalEntrySpec p2p(OwnerId from, OwnerId to, Amount amount, std::optional<std::string> key = std::nullopt)
  {
    JournalEntrySpec s = templates::makeSpec(JournalTemplate::P2pTransferred, test::meta());
    s.idempotencyKey   = std::move(key);
    s.transfers.push_back(TransferSpec{avail(from), avail(to), amount, std::nullopt});
    return s;
  }

  ReconcileReport reconcile()
  {
    Reconciler r(*catalog_, *storage_);
    return r.run();
  }

  std::unique_ptr<test::PostgresTestDb> db_;
  std::shared_ptr<Catalog> catalog_;
  std::shared_ptr<pg::PostgresStorage> storage_;
  std::unique_ptr<Ledger> ledger_;
};

std::map<AccountKey, std::pair<Amount, bool>> snapshot(StorageReader& s)
{
  std::map<AccountKey, std::pair<Amount, bool>> out;
  for (AccountId after = 0;;)
  {
    const auto batch = s.accountsAfter(after, 500);
    EXPECT_TRUE(batch.ok());
    if (batch.value.empty())
    {
      break;
    }
    for (const auto& a : batch.value)
    {
      const auto key = a ? ledger::rows::key(*a) : std::nullopt;
      EXPECT_TRUE(key.has_value()) << "an account row without a key";
      if (!a || !key)
      {
        return out;
      }
      out.insert_or_assign(*key, std::make_pair(a->balance().value(), a->status() == ledger_api::AccountStatus::Open));
      after = a->id().value();
    }
  }
  return out;
}

} // namespace

TEST_F(PostgresLedgerTest, SeededCatalogMatchesTheCode)
{
  const auto same = storage_->verifyCatalog(*catalog_);
  ASSERT_TRUE(same.ok()) << same.failure->message;
  EXPECT_TRUE(same.value.empty());
  // A chart that changed a type's description no longer matches the seeded tables.
  Catalog changed;
  for (const auto& [id, d] : catalog_->ownerTypes())
  {
    changed.addOwnerType(d);
  }
  for (const auto& [id, d] : catalog_->refTypes())
  {
    changed.addRefType(d);
  }
  for (const auto& [id, d] : catalog_->linkTypes())
  {
    changed.addLinkType(d);
  }
  for (const auto& [id, d] : catalog_->accountTypes())
  {
    changed.addAccountType(id == AccountType::HouseRake ? AccountTypeDef{ .id = d.id, .code = d.code, .ownerType = d.ownerType, .refType = d.refType, .allowNegative = d.allowNegative, .notes = "changed", } : d);
  }
  const auto diffs = storage_->verifyCatalog(changed);
  ASSERT_TRUE(diffs.ok()) << diffs.failure->message;
  ASSERT_EQ(diffs.value.size(), 1u);
  EXPECT_NE(test::itemAt(diffs.value, 0).find("DB has"), std::string::npos);
}

TEST_F(PostgresLedgerTest, PostsAndReadsBack)
{
  fund(1, 100);
  auto spec         = p2p(1, 2, 30, "k1");
  spec.links        = {Link{LinkType::GameRound, "r-1"}, Link{LinkType::GameSession, "t-1"}};
  spec.metadataJson = R"({"fee": 3})";
  auto* const first = boxpp::firstOf(spec.transfers);
  ASSERT_TRUE(first);
  first->groupRef = "0";
  auto out        = ledger_->post(spec);
  ASSERT_EQ(out.result, PostingResult::Posted) << out.message;
  EXPECT_EQ(reads().balance(avail(1)), 70);
  EXPECT_EQ(reads().balance(avail(2)), 30);

  const auto e = reads().entry(out.entryId);
  ASSERT_TRUE(e);
  EXPECT_EQ(test::plain(e->idempotency_key()), "k1");
  EXPECT_EQ(e->links().size(), 2u);
  ASSERT_EQ(e->transfers().size(), 1u);
  const auto* const transfer = test::modelAt(e->transfers(), 0);
  ASSERT_TRUE(transfer);
  EXPECT_EQ(test::plain(transfer->group_ref()), "0");
  ASSERT_EQ(e->postings().size(), 2u);
  const auto* const posting = test::modelAt(e->postings(), 0);
  ASSERT_TRUE(posting);
  EXPECT_EQ(posting->balance_after().value(), 70);
  EXPECT_EQ(reads().entriesByLink(Link{LinkType::GameRound, "r-1"}).size(), 1u);

  EXPECT_EQ(ledger_->post(spec).result, PostingResult::AlreadyPosted);
  EXPECT_EQ(ledger_->post(p2p(1, 2, 31, "k1")).result, PostingResult::IdempotencyConflict);
  EXPECT_EQ(ledger_->post(p2p(1, 2, 71)).result, PostingResult::InsufficientFunds);
  EXPECT_FALSE(reads().account(avail(3)));

  auto rev = ledger_->reverse(out.entryId, UpdateBalanceReason::WithdrawalCancelByPlayer, "test");
  ASSERT_EQ(rev.result, PostingResult::Posted) << rev.message;
  EXPECT_EQ(reads().balance(avail(1)), 100);
  EXPECT_EQ(ledger_->reverse(out.entryId, UpdateBalanceReason::WithdrawalCancelByPlayer, "test").result, PostingResult::AlreadyPosted);
  auto report = reconcile();
  EXPECT_TRUE(report.clean()) << test::describe(report);
}

TEST_F(PostgresLedgerTest, RefsAndKeysCompareExactly)
{
  // PostgreSQL compares text byte-wise: refs differing only by case or trailing space are different accounts.
  fund(1, 10);
  auto a = playerKey(AccountType::PlayerInPlay, 1, kEur, "Table");
  auto b = playerKey(AccountType::PlayerInPlay, 1, kEur, "table");
  ASSERT_EQ(ledger_
              ->post(templates::poker::boughtIn(test::meta(),
                                                1,
                                                "Table",
                                                Funds{
                                                  .unit   = kEur,
                                                  .amount = 4,
                                                },
                                                "x"))
              .result,
            PostingResult::Posted);
  ASSERT_EQ(ledger_
              ->post(templates::poker::boughtIn(test::meta(),
                                                1,
                                                "table",
                                                Funds{
                                                  .unit   = kEur,
                                                  .amount = 5,
                                                },
                                                "X"))
              .result,
            PostingResult::Posted);
  EXPECT_EQ(reads().balance(a), 4);
  EXPECT_EQ(reads().balance(b), 5);
}

TEST_F(PostgresLedgerTest, JournalIsAppendOnly)
{
  fund(1, 100);
  const auto c = db_->connect();
  ASSERT_TRUE(c.conn) << c.error;
  EXPECT_TRUE(pg::execute(*c.conn, "UPDATE ledger_posting SET amount = amount + 1"));
  EXPECT_TRUE(pg::execute(*c.conn, "DELETE FROM ledger_posting"));
  EXPECT_TRUE(pg::execute(*c.conn, "UPDATE ledger_transfer SET amount = 1"));
  EXPECT_TRUE(pg::execute(*c.conn, "DELETE FROM ledger_journal_entry"));
  EXPECT_TRUE(pg::execute(*c.conn, "UPDATE ledger_journal_entry SET reason_id = 0"));
}

TEST_F(PostgresLedgerTest, ReconcileDetectsADirectBalanceUpdate)
{
  fund(1, 100);
  const auto c = db_->connect();
  ASSERT_TRUE(c.conn) << c.error;
  EXPECT_FALSE(pg::execute(*c.conn, "UPDATE ledger_account SET balance = balance + 1000 WHERE type_id = 1"));
  auto r = reconcile();
  EXPECT_FALSE(r.clean());
  bool i2 = false;
  for (const auto& v : r.violations)
  {
    i2 |= v.invariant == "I2";
  }
  EXPECT_TRUE(i2) << test::describe(r);
}

TEST_F(PostgresLedgerTest, PostInTransactionIsAtomicWithTheCallersOwnRows)
{
  fund(1, 100);
  const auto connected = db_->connect();
  ASSERT_TRUE(connected.conn) << connected.error;
  auto& caller    = connected.conn;
  const auto rows = [&]() -> std::int64_t
  {
    // sqlpp11 throws: a failed count is -1, which no expectation below accepts.
    try // nothrow: sqlpp11
    {
      return static_cast<std::int64_t>(caller->execute("SELECT 1 FROM payment_tx")->result.records_size());
    }
    catch (const std::exception&)
    {
      return -1;
    }
  };
  pg::execute(*caller, "CREATE TABLE payment_tx (uuid VARCHAR(36) PRIMARY KEY, state VARCHAR(32))");

  pg::execute(*caller, "BEGIN");
  pg::execute(*caller, "INSERT INTO payment_tx VALUES ('w1', 'requested')");
  {
    auto tx  = pg::PostgresStorage::join(*caller);
    auto out = ledger_->postInTransaction(*tx, p2p(1, 2, 10, "w1:requested"));
    ASSERT_EQ(out.result, PostingResult::Posted) << out.message;
    EXPECT_TRUE(tx->commit()) << "the caller owns the transaction";
  }
  pg::execute(*caller, "ROLLBACK");
  EXPECT_EQ(reads().balance(avail(2)), 0);
  EXPECT_EQ(rows(), 0);

  pg::execute(*caller, "BEGIN");
  pg::execute(*caller, "INSERT INTO payment_tx VALUES ('w1', 'requested')");
  {
    auto tx = pg::PostgresStorage::join(*caller);
    ASSERT_EQ(ledger_->postInTransaction(*tx, p2p(1, 2, 10, "w1:requested")).result, PostingResult::Posted);
  }
  pg::execute(*caller, "COMMIT");
  EXPECT_EQ(reads().balance(avail(2)), 10);
  EXPECT_EQ(rows(), 1);
}

// Differential test: the PostgreSQL storage reproduces the in-memory oracle exactly.
TEST_F(PostgresLedgerTest, SameOperationsSameBalancesAsInMemoryOracle)
{
  for (std::uint32_t seed : {3u, 11u})
  {
    const auto created = test::PostgresTestDb::create();
    ASSERT_TRUE(created.db) << created.unavailable;
    ASSERT_FALSE(created.db->failure()) << created.db->failure()->message;
    auto storage = created.db->storage();
    Ledger onPostgres(catalog_, storage);
    test::MemoryLedger oracle;

    test::Scenario a(onPostgres, seed), b(oracle.ledger, seed);
    auto sa = a.run(400);
    auto sb = b.run(400);
    EXPECT_EQ(sa.results, sb.results) << "seed " << seed;
    auto mine     = snapshot(*storage);
    auto expected = snapshot(*oracle.storage);
    // Accounts created by rolled-back entries exist in neither; the rest must match exactly.
    EXPECT_EQ(mine, expected) << "seed " << seed;
    Reconciler rec(*catalog_, *storage);
    auto report = rec.run();
    EXPECT_TRUE(report.clean()) << test::describe(report);
  }
}

TEST_F(PostgresLedgerTest, ConcurrentTransfersConserveMoneyUnderDeadlocks)
{
  const int players = 10;
  for (int p = 1; p <= players; ++p)
  {
    fund(p, 10'000);
  }
  std::atomic<int> posted{0}, gaveUp{0};
  std::vector<std::thread> threads;
  for (int t = 0; t < 16; ++t)
  {
    threads.emplace_back(
      [&, t]
      {
        std::mt19937 rng(t + 100);
        for (int i = 0; i < 150; ++i)
        {
          // Multi-transfer entries over random accounts provoke lock-order conflicts.
          JournalEntrySpec s = templates::makeSpec(JournalTemplate::P2pTransferred, test::meta());
          for (int k = 0; k < 3; ++k)
          {
            OwnerId a = rng() % players + 1, b = rng() % players + 1;
            if (a != b)
            {
              s.transfers.push_back(TransferSpec{avail(a), avail(b), static_cast<Amount>(rng() % 20 + 1)});
            }
          }
          if (s.transfers.empty())
          {
            continue;
          }
          const auto result = ledger_->post(s).result;
          if (result == PostingResult::Posted)
          {
            ++posted;
          }
          if (result == PostingResult::Unavailable)
          {
            ++gaveUp;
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
    total += reads().balance(avail(p));
  }
  EXPECT_EQ(total, players * 10'000);
  EXPECT_GT(posted.load(), 2000);
  EXPECT_EQ(gaveUp.load(), 0);
  auto report = reconcile();
  EXPECT_TRUE(report.clean()) << test::describe(report);
}

TEST_F(PostgresLedgerTest, IdempotencyKeyRaceYieldsExactlyOnePosting)
{
  fund(1, 1000);
  std::atomic<int> posted{0}, already{0};
  std::vector<std::thread> threads;
  for (int t = 0; t < 12; ++t)
  {
    threads.emplace_back(
      [&]
      {
        auto r = ledger_->post(p2p(1, 2, 7, "the-same-webhook")).result;
        if (r == PostingResult::Posted)
        {
          ++posted;
        }
        if (r == PostingResult::AlreadyPosted)
        {
          ++already;
        }
      });
  }
  for (auto& th : threads)
  {
    th.join();
  }
  EXPECT_EQ(posted.load(), 1);
  EXPECT_EQ(already.load(), 11);
  EXPECT_EQ(reads().balance(avail(2)), 7);
}

// Twelve rollback callbacks of the same bet, each with its own id, at once: the check that the bet
// wasn't rolled back already runs under the account locks, so the stake comes back exactly once.
TEST_F(PostgresLedgerTest, ConcurrentRollbacksOfOneBetReturnTheStakeOnce)
{
  fund(1, 1000);
  const auto bet = ledger_->post(templates::casino::betPlaced(test::meta(UpdateBalanceReason::CasinoBet),
                                                              {
                                                                .player         = 1,
                                                                .aggregator     = "agg",
                                                                .roundId        = "r1",
                                                                .aggregatorTxId = "b1",
                                                                .stake =
                                                                  Funds{
                                                                    .unit   = kEur,
                                                                    .amount = 300,
                                                                  },
                                                              }));
  ASSERT_EQ(bet.result, PostingResult::Posted) << bet.message;
  std::atomic<std::uint32_t> posted{0};
  std::atomic<std::uint32_t> refused{0};
  std::vector<std::thread> threads;
  for (std::uint32_t t = 0; t < 12; ++t)
  {
    threads.emplace_back(
      [&, t]
      {
        const auto r = ledger_
                         ->post(templates::casino::rolledBack(test::meta(UpdateBalanceReason::CasinoRollback),
                                                              {
                                                                .player         = 1,
                                                                .unit           = kEur,
                                                                .aggregator     = "agg",
                                                                .roundId        = "r1",
                                                                .aggregatorTxId = "rb" + std::to_string(t),
                                                                .targetTxIds    = {"b1"},
                                                                .targetEntries  = {bet.entryId},
                                                                .legs           = {{
                                                                            .account  = AccountType::PlayerAvailable,
                                                                            .toPlayer = -300,
                                                                }},
                                                              }))
                         .result;
        if (r == PostingResult::Posted)
        {
          ++posted;
        }
        if (r == PostingResult::PreconditionFailed)
        {
          ++refused;
        }
      });
  }
  for (auto& th : threads)
  {
    th.join();
  }
  EXPECT_EQ(posted.load(), 1u);
  EXPECT_EQ(refused.load(), 11u);
  EXPECT_EQ(reads().balance(avail(1)), 1000);
  const auto r = reconcile();
  EXPECT_TRUE(r.clean()) << test::describe(r);
}

TEST_F(PostgresLedgerTest, ConcurrentLazyAccountCreation)
{
  // Many threads create the same new accounts at once (first buy-in at a new table).
  for (int p = 1; p <= 8; ++p)
  {
    fund(p, 100);
  }
  std::vector<std::thread> threads;
  std::atomic<int> posted{0};
  for (int t = 0; t < 8; ++t)
  {
    threads.emplace_back(
      [&, t]
      {
        for (int i = 0; i < 10; ++i)
        {
          auto s = templates::promo::credited(test::meta(),
                                              t + 1,
                                              "same-new-campaign",
                                              Funds{
                                                .unit   = kEur,
                                                .amount = 1,
                                              },
                                              "c" + std::to_string(t) + ":" + std::to_string(i));
          if (ledger_->post(s).result == PostingResult::Posted)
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
  EXPECT_EQ(posted.load(), 80);
  EXPECT_EQ(reads().balance(houseKey(AccountType::HouseBonusExpense, kEur, "same-new-campaign")), -80);
}

TEST_F(PostgresLedgerTest, ConcurrentBonusBetsNeverSpendMoreThanThePlayerHas)
{
  using namespace templates::casino;
  fund(1, 300);
  const Funds deposit{
    .unit   = kEur,
    .amount = 200,
  };
  ASSERT_EQ(ledger_->post(depositReserved(test::meta(), 1, "dep-x", deposit)).result, PostingResult::Posted);
  const ActivateArgs act{
    .owner =
      {
        .player  = 1,
        .unit    = kEur,
        .bonusId = "bonus-x",
      },
    .depositUuid = "dep-x",
    .cashoutCap =
      Funds{
        .unit   = kEur,
        .amount = 2000,
      },
  };
  ASSERT_EQ(ledger_->post(bonusActivated(test::meta(), act)).result, PostingResult::Posted);
  std::vector<std::thread> threads;
  for (int t = 0; t < 8; ++t)
  {
    threads.emplace_back(
      [&, t]
      {
        for (int i = 0; i < 10; ++i)
        {
          const BetArgs b{
            .player         = 1,
            .aggregator     = "slotegrator",
            .roundId        = "r",
            .aggregatorTxId = "c" + std::to_string(t) + "-" + std::to_string(i),
            .stake =
              Funds{
                .unit   = kEur,
                .amount = 5,
              },
            .bonusId = "bonus-x",
          };
          ledger_->post(betPlaced(test::meta(), b));
        }
      });
  }
  for (auto& th : threads)
  {
    th.join();
  }
  // 80 bets of 5 against 300 (200 of it the bonus's deposit): 60 post, the deposit first.
  auto clearing = houseKey(AccountType::CasinoAggregatorClearing, kEur, "slotegrator");
  EXPECT_EQ(reads().balance(clearing), 300);
  EXPECT_EQ(reads().balance(playerKey(AccountType::PlayerBonusDeposit, 1, kEur, "bonus-x")), 0);
  EXPECT_EQ(reads().balance(avail(1)), 0);
  auto report = reconcile();
  EXPECT_TRUE(report.clean()) << test::describe(report);
}
