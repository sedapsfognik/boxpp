// Tests against a real PostgreSQL. Each test gets a fresh database with the service's migrations
// (db/ledger/migrations) applied. Skipped when PostgreSQL is unreachable or LEDGER_TEST_POSTGRES=0.

#include "AccountDataValidator.hpp"
#include "AccountTypeDefValidator.hpp"
#include "CasinoBetPlacedValidator.hpp"
#include "CasinoBonusActivatedValidator.hpp"
#include "CasinoDepositReservedValidator.hpp"
#include "CasinoRolledBackValidator.hpp"
#include "PokerBoughtInValidator.hpp"
#include "PromoCreditedValidator.hpp"
#include "RolledBackValidator.hpp"
#include "Scenario.hpp"
#include "generated/cpp/types/CatalogNotes.hpp"
#include "ledger/core/Errors.hpp"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <exception>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

using namespace ledger;
using namespace ledger::chart;
using ledger::test::availableAccount;
using ledger::test::fundsJson;
using ledger::test::kEur;
using ledger::test::moneyJson;
using ledger::test::must;
using ledger::test::p2p;
using ledger::test::strong;

namespace
{

// Player `p` buys `chips` (EUR) in at `table` with `key`.
PokerBoughtIn buyIn(const std::uint64_t p, const std::string& table, const Amount chips, const std::string& key) noexcept
{
  return test::request<PokerBoughtInValidator>(R"({"player_id":)" + std::to_string(p) + R"(,"idempotency_key":")" + key + R"(","reason_id":12,"table_id":")" +
                                               table + R"(","funds":)" + fundsJson(kEur, chips) + "}");
}

// Player 1's casino round at `aggregator`: callback `tx` of round `roundId`, with the bonus that owns
// it, if any.
std::string roundJson(
  const std::string& aggregator, const std::string& roundId, const std::string& tx, const UpdateBalanceReason why, const std::string& bonus = {}) noexcept
{
  return R"({"player_id":1,"aggregator_id":")" + aggregator + R"(","round_id":")" + roundId + R"(","aggregator_tx_id":")" + tx + R"(")" +
         (bonus.empty() ? std::string() : R"(,"bonus_id":")" + bonus + R"(")") + R"(,"reason_id":)" + std::to_string(ledger_api::toInt(why));
}

// `spec` with its draft's fields changed by `change` (its planner kept).
JournalEntrySpec changed(const JournalEntrySpec& spec, const std::function<void(JournalEntryDraft::Fields&)>& change) noexcept
{
  auto fields = spec.fields();
  change(fields);
  return must(templates::spec(fields, spec.planner));
}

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
    ASSERT_FALSE(db_->failure()) << db_->failure()->message().value();
    catalog_ = standardCatalog();
    storage_ = db_->storage();
    ledger_  = std::make_unique<Ledger>(catalog_, storage_, test::options(20));
  }

  test::Reads reads() const noexcept
  {
    return test::Reads{*ledger_};
  }

  // Credits player `p`'s available EUR.
  void fund(const std::uint64_t p, const Amount amount) noexcept
  {
    test::fund(*ledger_, availableAccount(p), amount, "fund:" + std::to_string(p) + ":" + std::to_string(++funded_));
  }

  ReconcileReport reconcile() noexcept
  {
    Reconciler r(*catalog_, *storage_);
    return r.run();
  }

  std::unique_ptr<test::PostgresTestDb> db_;
  std::shared_ptr<Catalog> catalog_;
  std::shared_ptr<pg::PostgresStorage> storage_;
  std::unique_ptr<Ledger> ledger_;
  std::uint64_t funded_ = 0;
};

// Every account a storage holds: its balance and status.
std::map<Account, std::pair<Amount, AccountStatus>> snapshot(StorageReader& s) noexcept
{
  std::map<Account, std::pair<Amount, AccountStatus>> out;
  std::optional<AccountId> after;
  for (;;)
  {
    const auto batch      = s.accountsAfter(after, 500);
    const auto* const got = valueOf(batch);
    EXPECT_TRUE(got) << failureOf(batch).message().value();
    if (!got || got->empty())
    {
      return out;
    }
    for (const auto& a : *got)
    {
      out.insert_or_assign(AccountDataValidator::toAccount(a), std::make_pair(a.balance().value(), a.status_id()));
      after = a.id();
    }
  }
}

} // namespace

TEST_F(PostgresLedgerTest, SeededCatalogMatchesTheCode)
{
  const auto same = storage_->verifyCatalog(*catalog_);
  ASSERT_TRUE(same.ok()) << failureOf(same).message().value();
  EXPECT_TRUE(same.value->empty());
  // A chart that changed a type's description no longer matches the seeded tables.
  Catalog changedChart;
  for (const auto& [id, d] : catalog_->ownerTypes())
  {
    changedChart.addOwnerType(d);
  }
  for (const auto& [id, d] : catalog_->refTypes())
  {
    changedChart.addRefType(d);
  }
  for (const auto& [id, d] : catalog_->linkTypes())
  {
    changedChart.addLinkType(d);
  }
  for (const auto& [id, d] : catalog_->accountTypes())
  {
    auto fields  = d.fields();
    fields.notes = id == AccountType::HouseRake ? strong<ledger_api::CatalogNotes>("changed") : d.notes();
    changedChart.addAccountType(test::make<AccountTypeDefValidator>(fields));
  }
  const auto diffs = storage_->verifyCatalog(changedChart);
  ASSERT_TRUE(diffs.ok()) << failureOf(diffs).message().value();
  ASSERT_EQ(diffs.value->size(), 1u);
  EXPECT_NE(test::itemAt(*diffs.value, 0).find("DB has"), std::string::npos);
}

TEST_F(PostgresLedgerTest, PostsAndReadsBack)
{
  fund(1, 100);
  const auto round = templates::gameRoundLink(strong<ledger_api::RefId>("r-1"));
  const auto spec =
    changed(p2p(1, 2, 30, "k1"),
            [&round](JournalEntryDraft::Fields& f) noexcept
            {
              f.links     = {round, templates::gameSessionLink(strong<ledger_api::RefId>("t-1"))};
              f.metadata  = R"({"fee": 3})";
              f.transfers = {templates::transfer(availableAccount(1), availableAccount(2), strong<PositiveCents>(30), strong<ledger_api::GroupRef>("0"))};
            });
  const auto out = ledger_->post(spec);
  ASSERT_EQ(out.result(), PostingResult::Posted) << test::words(out);
  ASSERT_TRUE(out.journal_entry_id());
  EXPECT_EQ(reads().balance(availableAccount(1)), 70);
  EXPECT_EQ(reads().balance(availableAccount(2)), 30);

  const auto e = reads().journalEntry(out);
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
  EXPECT_EQ(reads().journalEntriesByLink(round).size(), 1u);

  EXPECT_EQ(ledger_->post(spec).result(), PostingResult::AlreadyPosted);
  EXPECT_EQ(ledger_->post(p2p(1, 2, 31, "k1")).result(), PostingResult::IdempotencyConflict);
  EXPECT_EQ(ledger_->post(p2p(1, 2, 71)).result(), PostingResult::InsufficientFunds);
  EXPECT_FALSE(reads().account(availableAccount(3)));

  const auto rev = ledger_->reverse(*out.journal_entry_id(), UpdateBalanceReason::WithdrawalCancelByPlayer, strong<Actor>("test"));
  ASSERT_EQ(rev.result(), PostingResult::Posted) << test::words(rev);
  EXPECT_EQ(reads().balance(availableAccount(1)), 100);
  EXPECT_EQ(ledger_->reverse(*out.journal_entry_id(), UpdateBalanceReason::WithdrawalCancelByPlayer, strong<Actor>("test")).result(),
            PostingResult::AlreadyPosted);
  const auto report = reconcile();
  EXPECT_TRUE(clean(report)) << test::describe(report);
}

TEST_F(PostgresLedgerTest, RefsAndKeysCompareExactly)
{
  // PostgreSQL compares text byte-wise: refs differing only by case or trailing space are different accounts.
  fund(1, 10);
  const auto upperAccount = templates::playerInPlayAccount(strong<ledger_api::PlayerId>(1), kEur, strong<ledger_api::RefId>("Table"));
  const auto lowerAccount = templates::playerInPlayAccount(strong<ledger_api::PlayerId>(1), kEur, strong<ledger_api::RefId>("table"));
  ASSERT_EQ(ledger_->post(templates::poker::boughtIn(buyIn(1, "Table", 4, "x"))).result(), PostingResult::Posted);
  ASSERT_EQ(ledger_->post(templates::poker::boughtIn(buyIn(1, "table", 5, "X"))).result(), PostingResult::Posted);
  EXPECT_EQ(reads().balance(upperAccount), 4);
  EXPECT_EQ(reads().balance(lowerAccount), 5);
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
  const auto r = reconcile();
  EXPECT_FALSE(clean(r));
  const bool i2 = std::any_of(r.violations().begin(),
                              r.violations().end(),
                              [](const Violation& v) noexcept
                              {
                                return v.invariant().value() == "I2";
                              });
  EXPECT_TRUE(i2) << test::describe(r);
}

TEST_F(PostgresLedgerTest, PostInTransactionIsAtomicWithTheCallersOwnRows)
{
  fund(1, 100);
  const auto connected = db_->connect();
  ASSERT_TRUE(connected.conn) << connected.error;
  auto& caller    = *connected.conn;
  const auto rows = [&caller]() noexcept -> std::int64_t
  {
    // sqlpp11 throws: a failed count is -1, which no expectation below accepts.
    try // nothrow: sqlpp11
    {
      return static_cast<std::int64_t>(caller.execute("SELECT 1 FROM payment_tx")->result.records_size());
    }
    catch (const std::exception&)
    {
      return -1;
    }
  };
  pg::execute(caller, "CREATE TABLE payment_tx (uuid VARCHAR(36) PRIMARY KEY, state VARCHAR(32))");

  pg::execute(caller, "BEGIN");
  pg::execute(caller, "INSERT INTO payment_tx VALUES ('w1', 'requested')");
  {
    const auto tx = pg::PostgresStorage::join(caller);
    ASSERT_TRUE(tx);
    const auto out = ledger_->postInTransaction(*tx, p2p(1, 2, 10, "w1:requested"));
    ASSERT_EQ(out.result(), PostingResult::Posted) << test::words(out);
    EXPECT_TRUE(tx->commit()) << "the caller owns the transaction";
  }
  pg::execute(caller, "ROLLBACK");
  EXPECT_EQ(reads().balance(availableAccount(2)), 0);
  EXPECT_EQ(rows(), 0);

  pg::execute(caller, "BEGIN");
  pg::execute(caller, "INSERT INTO payment_tx VALUES ('w1', 'requested')");
  {
    const auto tx = pg::PostgresStorage::join(caller);
    ASSERT_TRUE(tx);
    ASSERT_EQ(ledger_->postInTransaction(*tx, p2p(1, 2, 10, "w1:requested")).result(), PostingResult::Posted);
  }
  pg::execute(caller, "COMMIT");
  EXPECT_EQ(reads().balance(availableAccount(2)), 10);
  EXPECT_EQ(rows(), 1);
}

// Differential test: the PostgreSQL storage reproduces the in-memory oracle exactly.
TEST_F(PostgresLedgerTest, SameOperationsSameBalancesAsInMemoryOracle)
{
  for (const std::uint32_t seed : {3u, 11u})
  {
    const auto created = test::PostgresTestDb::create();
    ASSERT_TRUE(created.db) << created.unavailable;
    ASSERT_FALSE(created.db->failure()) << created.db->failure()->message().value();
    const auto storage = created.db->storage();
    Ledger onPostgres(catalog_, storage, test::options());
    test::MemoryLedger oracle;

    test::Scenario a(onPostgres, seed);
    test::Scenario b(oracle.ledger, seed);
    const auto sa = a.run(400);
    const auto sb = b.run(400);
    EXPECT_EQ(sa.results, sb.results) << "seed " << seed;
    // Accounts created by rolled-back entries exist in neither; the rest must match exactly.
    EXPECT_EQ(snapshot(*storage), snapshot(*oracle.storage)) << "seed " << seed;
    Reconciler rec(*catalog_, *storage);
    const auto report = rec.run();
    EXPECT_TRUE(clean(report)) << test::describe(report);
  }
}

TEST_F(PostgresLedgerTest, ConcurrentTransfersConserveMoneyUnderDeadlocks)
{
  constexpr std::uint64_t kPlayers = 10;
  for (std::uint64_t p = 1; p <= kPlayers; ++p)
  {
    fund(p, 10'000);
  }
  std::atomic<std::uint32_t> posted{0};
  std::atomic<std::uint32_t> gaveUp{0};
  std::vector<std::thread> threads;
  for (std::uint32_t t = 0; t < 16; ++t)
  {
    threads.emplace_back(
      [this, &posted, &gaveUp, t]() noexcept
      {
        std::mt19937 rng(t + 100);
        for (std::uint32_t i = 0; i < 150; ++i)
        {
          // Multi-transfer entries over random accounts provoke lock-order conflicts.
          std::vector<TransferLine> transfers;
          for (std::uint32_t k = 0; k < 3; ++k)
          {
            const std::uint64_t a = rng() % kPlayers + 1;
            const std::uint64_t b = rng() % kPlayers + 1;
            if (a != b)
            {
              transfers.push_back(must(templates::transfer(availableAccount(a), availableAccount(b), static_cast<Amount>(rng() % 20) + 1)));
            }
          }
          if (transfers.empty())
          {
            continue;
          }
          const auto result = ledger_
                                ->post(must(templates::spec({
                                  .template_id      = JournalTemplate::P2pTransferred,
                                  .template_version = version1(),
                                  .reason_id        = UpdateBalanceReason::TransferMoneyP2P,
                                  .transfers        = transfers,
                                })))
                                .result();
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
  for (std::uint64_t p = 1; p <= kPlayers; ++p)
  {
    total += reads().balance(availableAccount(p));
  }
  EXPECT_EQ(total, static_cast<Amount>(kPlayers) * 10'000);
  EXPECT_GT(posted.load(), 2000u);
  EXPECT_EQ(gaveUp.load(), 0u);
  const auto report = reconcile();
  EXPECT_TRUE(clean(report)) << test::describe(report);
}

TEST_F(PostgresLedgerTest, IdempotencyKeyRaceYieldsExactlyOnePosting)
{
  fund(1, 1000);
  std::atomic<std::uint32_t> posted{0};
  std::atomic<std::uint32_t> already{0};
  std::vector<std::thread> threads;
  for (std::uint32_t t = 0; t < 12; ++t)
  {
    threads.emplace_back(
      [this, &posted, &already]() noexcept
      {
        const auto r = ledger_->post(p2p(1, 2, 7, "the-same-webhook")).result();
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
  EXPECT_EQ(posted.load(), 1u);
  EXPECT_EQ(already.load(), 11u);
  EXPECT_EQ(reads().balance(availableAccount(2)), 7);
}

// Twelve rollback callbacks of the same bet, each with its own id, at once: the check that the bet
// wasn't rolled back already runs under the account locks, so the stake comes back exactly once.
TEST_F(PostgresLedgerTest, ConcurrentRollbacksOfOneBetReturnTheStakeOnce)
{
  fund(1, 1000);
  const auto bet = ledger_->post(templates::casino::betPlaced(
    test::request<CasinoBetPlacedValidator>(roundJson("agg", "r1", "b1", UpdateBalanceReason::CasinoBet) + R"(,"stake":)" + fundsJson(kEur, 300) + "}")));
  ASSERT_EQ(bet.result(), PostingResult::Posted) << test::words(bet);
  ASSERT_TRUE(bet.journal_entry_id());
  const JournalEntryId betEntry = *bet.journal_entry_id();
  const RolledBack stake        = test::make<RolledBackValidator>({
           .type_id   = AccountType::PlayerAvailable,
           .to_player = strong<NonZeroCents>(-300),
  });
  std::atomic<std::uint32_t> posted{0};
  std::atomic<std::uint32_t> refused{0};
  std::vector<std::thread> threads;
  for (std::uint32_t t = 0; t < 12; ++t)
  {
    threads.emplace_back(
      [this, &posted, &refused, &betEntry, &stake, t]() noexcept
      {
        const auto request = test::request<CasinoRolledBackValidator>(roundJson("agg", "r1", "rb" + std::to_string(t), UpdateBalanceReason::CasinoRollback) +
                                                                      R"(,"money_config":)" + moneyJson(kEur) + R"(,"target_tx_ids":["b1"]})");
        const auto r       = ledger_->post(templates::casino::rolledBack(request, {stake}, {betEntry})).result();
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
  EXPECT_EQ(reads().balance(availableAccount(1)), 1000);
  const auto r = reconcile();
  EXPECT_TRUE(clean(r)) << test::describe(r);
}

TEST_F(PostgresLedgerTest, ConcurrentLazyAccountCreation)
{
  // Many threads create the same new accounts at once (first buy-in at a new table).
  for (std::uint64_t p = 1; p <= 8; ++p)
  {
    fund(p, 100);
  }
  std::vector<std::thread> threads;
  std::atomic<std::uint32_t> posted{0};
  for (std::uint32_t t = 0; t < 8; ++t)
  {
    threads.emplace_back(
      [this, &posted, t]() noexcept
      {
        for (std::uint32_t i = 0; i < 10; ++i)
        {
          const auto s = templates::promo::credited(test::request<PromoCreditedValidator>(
            R"({"player_id":)" + std::to_string(t + 1) + R"(,"idempotency_key":"c)" + std::to_string(t) + ":" + std::to_string(i) +
            R"(","reason_id":19,"campaign_id":"same-new-campaign","funds":)" + fundsJson(kEur, 1) + "}"));
          if (ledger_->post(s).result() == PostingResult::Posted)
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
  EXPECT_EQ(posted.load(), 80u);
  EXPECT_EQ(reads().balance(templates::houseBonusExpenseAccount(kEur, strong<ledger_api::RefId>("same-new-campaign"))), -80);
}

TEST_F(PostgresLedgerTest, ConcurrentBonusBetsNeverSpendMoreThanThePlayerHas)
{
  using namespace templates::casino;
  fund(1, 300);
  const std::string deposit = test::uuid(1);
  ASSERT_EQ(ledger_
              ->post(depositReserved(
                test::request<CasinoDepositReservedValidator>(R"({"player_id":1,"deposit_id":")" + deposit + R"(","funds":)" + fundsJson(kEur, 200) + "}")))
              .result(),
            PostingResult::Posted);
  ASSERT_EQ(ledger_
              ->post(bonusActivated(test::request<CasinoBonusActivatedValidator>(R"({"player_id":1,"bonus_id":"bonus-x","deposit_id":")" + deposit +
                                                                                 R"(","money_config":)" + moneyJson(kEur) + R"(,"cashout_cap":)" +
                                                                                 fundsJson(kEur, 2000) + "}")))
              .result(),
            PostingResult::Posted);
  std::vector<std::thread> threads;
  for (std::uint32_t t = 0; t < 8; ++t)
  {
    threads.emplace_back(
      [this, t]() noexcept
      {
        for (std::uint32_t i = 0; i < 10; ++i)
        {
          ledger_->post(betPlaced(test::request<CasinoBetPlacedValidator>(
            roundJson("slotegrator", "r", "c" + std::to_string(t) + "-" + std::to_string(i), UpdateBalanceReason::CasinoBet, "bonus-x") + R"(,"stake":)" +
            fundsJson(kEur, 5) + "}")));
        }
      });
  }
  for (auto& th : threads)
  {
    th.join();
  }
  // 80 bets of 5 against 300 (200 of it the bonus's deposit): 60 post, the deposit first.
  EXPECT_EQ(reads().balance(templates::casinoAggregatorClearingAccount(strong<ledger_api::RefId>("slotegrator"), kEur)), 300);
  EXPECT_EQ(reads().balance(templates::playerBonusDepositAccount(strong<ledger_api::PlayerId>(1), kEur, strong<ledger_api::RefId>("bonus-x"))), 0);
  EXPECT_EQ(reads().balance(availableAccount(1)), 0);
  const auto report = reconcile();
  EXPECT_TRUE(clean(report)) << test::describe(report);
}
