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
#include "generated/cpp/types/CatalogNotes.hpp"
#include "logic/core/AsCents.hpp"
#include "logic/core/Catalog.hpp"
#include "logic/core/JournalEntrySpec.hpp"
#include "logic/core/ProtocolTypes.hpp"
#include "logic/core/TextForPeople.hpp"
#include "logic/operations/Accounts.hpp"
#include "logic/operations/JournalEntries.hpp"
#include "logic/operations/Links.hpp"
#include "logic/operations/Transfers.hpp"
#include "logic/operations/casino/CasinoOperations.hpp"
#include "logic/operations/chart/LedgerOperationVersions.hpp"
#include "logic/operations/other/OtherOperations.hpp"
#include "logic/operations/poker/PokerOperations.hpp"
#include "service/LedgerService.hpp"
#include "service/reconcile/IsClean.hpp"
#include "service/reconcile/Reconciler.hpp"
#include "storage/PostgresStorage.hpp"
#include "storage/RawSql.hpp"
#include "storage/engine/Ledger.hpp"
#include "storage/engine/StorageReader.hpp"
#include "support/LedgerAnswers.hpp"
#include "support/MemoryLedger.hpp"
#include "support/P2pSpec.hpp"
#include "support/PostgresLedgerTest.hpp"
#include "support/PostgresTestDb.hpp"
#include "support/RequestJson.hpp"
#include "support/Scenario.hpp"
#include "support/TestAccess.hpp"
#include "support/TestAccounts.hpp"
#include "support/TestMoney.hpp"
#include "support/TestOptions.hpp"
#include "support/TestReconcileOptions.hpp"
#include "support/TestValues.hpp"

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

#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <gtest/gtest.h>

using namespace ledger;
using namespace ledger::chart;
using ledger::test::availableAccount;
using ledger::test::fundsJson;
using ledger::test::kEur;
using ledger::test::moneyJson;
using ledger::test::must;
using ledger::test::p2pSpec;
using ledger::test::PostgresLedgerTest;
using ledger::test::strong;

namespace
{

// Player `player` buys `chips` (EUR) in at `table` with `key`.
PokerBoughtIn buyIn(const std::uint64_t player, const std::string& table, const std::int64_t chips, const std::string& key) noexcept
{
  return test::request<PokerBoughtInValidator>(R"({"player_id":)" + std::to_string(player) + R"(,"idempotency_key":")" + key +
                                               R"(","reason_id":12,"table_id":")" + table + R"(","funds":)" + fundsJson(kEur, chips) + "}");
}

// Player 1's casino round at `aggregator`: callback `callbackId` of round `roundId`, with the bonus that owns
// it, if any.
std::string roundJson(const std::string& aggregator,
                      const std::string& roundId,
                      const std::string& callbackId,
                      const UpdateBalanceReason why,
                      const std::string& bonus = {}) noexcept
{
  return R"({"player_id":1,"aggregator_id":")" + aggregator + R"(","round_id":")" + roundId + R"(","aggregator_tx_id":")" + callbackId + R"(")" +
         (bonus.empty() ? std::string() : R"(,"bonus_id":")" + bonus + R"(")") + R"(,"reason_id":)" + std::to_string(ledger_api::toInt(why));
}

// `spec` with its draft's fields changed by `change` (its planner kept).
JournalEntrySpec changed(const JournalEntrySpec& spec, const std::function<void(JournalEntryDraft::Fields&)>& change) noexcept
{
  JournalEntryDraft::Fields fields = spec.fields();
  change(fields);
  return must(operations::getJournalEntrySpec(fields, spec.planner));
}

// Every account a storage holds: its balance and status.
std::map<Account, std::pair<std::int64_t, AccountStatus>> snapshot(StorageReader& storage) noexcept
{
  std::map<Account, std::pair<std::int64_t, AccountStatus>> accounts;
  std::optional<AccountId> after;
  for (;;)
  {
    const boxpp::StorageResult<std::vector<AccountData>> accountsAfter = storage.getAccountsAfter(after, 500);
    const std::vector<AccountData>* const rows                         = valueOf(accountsAfter);
    EXPECT_TRUE(rows) << errorOf(accountsAfter).message();
    if (!rows || rows->empty())
    {
      return accounts;
    }

    for (const AccountData& account : *rows)
    {
      accounts.insert_or_assign(AccountDataValidator::toAccount(account), std::make_pair(account.balance().value(), account.status_id()));
      after = account.id();
    }
  }
}

// The rows of the caller's own table payment_tx, or -1 when they can't be counted (sqlpp11 throws:
// -1 is what no expectation accepts).
std::int64_t paymentRows(sqlpp::postgresql::connection& caller) noexcept
{
  try // nothrow: sqlpp11
  {
    return static_cast<std::int64_t>(caller.execute("SELECT 1 FROM payment_tx")->result.records_size());
  }
  catch (const std::exception&)
  {
    return -1;
  }
}

} // namespace

TEST_F(PostgresLedgerTest, SeededCatalogMatchesTheCode)
{
  const boxpp::StorageResult<std::vector<std::string>> same = storage_->verifyCatalog(*catalog_);
  ASSERT_TRUE(same.ok()) << errorOf(same).message();
  EXPECT_TRUE(same.value->empty());
  // A chart that changed a type's description no longer matches the seeded tables.
  Catalog changedChart;
  for (const auto& [id, definition] : catalog_->getOwnerTypes())
  {
    changedChart.addOwnerType(definition);
  }

  for (const auto& [id, definition] : catalog_->getAccountRefTypes())
  {
    changedChart.addAccountRefType(definition);
  }

  for (const auto& [id, definition] : catalog_->getLinkTypes())
  {
    changedChart.addLinkType(definition);
  }

  for (const auto& [id, definition] : catalog_->getAccountTypes())
  {
    AccountTypeDef::Fields fields = definition.fields();
    fields.notes                  = id == AccountType::HouseRake ? strong<ledger_api::CatalogNotes>("changed") : definition.notes();
    changedChart.addAccountType(test::make<AccountTypeDefValidator>(fields));
  }

  const boxpp::StorageResult<std::vector<std::string>> diffs = storage_->verifyCatalog(changedChart);
  ASSERT_TRUE(diffs.ok()) << errorOf(diffs).message();
  ASSERT_EQ(diffs.value->size(), 1u);
  EXPECT_NE(test::itemAt(*diffs.value, 0).find("DB has"), std::string::npos);
}

TEST_F(PostgresLedgerTest, PostsAndReadsBack)
{
  fund(1, 100);
  const JournalEntryLink round = operations::getGameRoundLink(strong<ledger_api::ExternalRefId>("r-1"));

  const JournalEntrySpec spec =
    changed(p2pSpec(1, 2, 30, "k1"),
            [&round](JournalEntryDraft::Fields& fields) noexcept
            {
              fields.links     = {round, operations::getGameSessionLink(strong<ledger_api::ExternalRefId>("t-1"))};
              fields.metadata  = R"({"fee": 3})";
              fields.transfers = {operations::transfer(availableAccount(1), availableAccount(2), strong<PositiveCents>(30), strong<ledger_api::GroupRef>("0"))};
            });

  const PostingOutcome posted = ledger_->post(spec);
  ASSERT_EQ(posted.result(), PostingResult::Posted) << test::refusalWords(posted);
  ASSERT_TRUE(posted.journal_entry_id());
  EXPECT_EQ(reads().getBalance(availableAccount(1)), 70);
  EXPECT_EQ(reads().getBalance(availableAccount(2)), 30);

  const std::optional<JournalEntryData> journalEntry = reads().getJournalEntry(posted);
  ASSERT_TRUE(journalEntry);
  EXPECT_EQ(test::plainValue(journalEntry->idempotency_key()), "k1");
  EXPECT_EQ(journalEntry->links().size(), 2u);
  ASSERT_EQ(journalEntry->transfers().size(), 1u);
  const TransferData* const transfer = test::modelAt(journalEntry->transfers(), 0);
  ASSERT_TRUE(transfer);
  EXPECT_EQ(test::plainValue(transfer->group_ref()), "0");
  ASSERT_EQ(journalEntry->postings().size(), 2u);
  const PostingData* const posting = test::modelAt(journalEntry->postings(), 0);
  ASSERT_TRUE(posting);
  EXPECT_EQ(posting->balance_after().value(), 70);
  EXPECT_EQ(reads().getJournalEntriesByLink(round).size(), 1u);

  EXPECT_EQ(ledger_->post(spec).result(), PostingResult::AlreadyPosted);
  EXPECT_EQ(ledger_->post(p2pSpec(1, 2, 31, "k1")).result(), PostingResult::IdempotencyConflict);
  EXPECT_EQ(ledger_->post(p2pSpec(1, 2, 71)).result(), PostingResult::InsufficientFunds);
  EXPECT_FALSE(reads().getAccount(availableAccount(3)));

  const PostingOutcome reversed = ledger_->reverse(*posted.journal_entry_id(), UpdateBalanceReason::WithdrawalCancelByPlayer, strong<Actor>("test"));
  ASSERT_EQ(reversed.result(), PostingResult::Posted) << test::refusalWords(reversed);
  EXPECT_EQ(reads().getBalance(availableAccount(1)), 100);
  EXPECT_EQ(ledger_->reverse(*posted.journal_entry_id(), UpdateBalanceReason::WithdrawalCancelByPlayer, strong<Actor>("test")).result(),
            PostingResult::AlreadyPosted);
  const ReconcileReport report = reconcile();
  EXPECT_TRUE(isClean(report)) << test::findingsText(report);
}

TEST_F(PostgresLedgerTest, RefsAndKeysCompareExactly)
{
  // PostgreSQL compares text byte-wise: refs differing only by case or trailing space are different accounts.
  fund(1, 10);
  const Account upperAccount = operations::getPlayerInPlayAccount(strong<ledger_api::PlayerId>(1), kEur, strong<ledger_api::ExternalRefId>("Table"));
  const Account lowerAccount = operations::getPlayerInPlayAccount(strong<ledger_api::PlayerId>(1), kEur, strong<ledger_api::ExternalRefId>("table"));
  ASSERT_EQ(ledger_->post(LedgerService::planPokerBoughtIn(buyIn(1, "Table", 4, "x"))).result(), PostingResult::Posted);
  ASSERT_EQ(ledger_->post(LedgerService::planPokerBoughtIn(buyIn(1, "table", 5, "X"))).result(), PostingResult::Posted);
  EXPECT_EQ(reads().getBalance(upperAccount), 4);
  EXPECT_EQ(reads().getBalance(lowerAccount), 5);
}

TEST_F(PostgresLedgerTest, JournalIsAppendOnly)
{
  fund(1, 100);
  const test::TestConnection direct = db_->connect();
  ASSERT_TRUE(direct.connection) << direct.error;
  EXPECT_FALSE(pg::execute(*direct.connection, "UPDATE ledger_posting SET amount = amount + 1").ok());
  EXPECT_FALSE(pg::execute(*direct.connection, "DELETE FROM ledger_posting").ok());
  EXPECT_FALSE(pg::execute(*direct.connection, "UPDATE ledger_transfer SET amount = 1").ok());
  EXPECT_FALSE(pg::execute(*direct.connection, "DELETE FROM ledger_journal_entry").ok());
  EXPECT_FALSE(pg::execute(*direct.connection, "UPDATE ledger_journal_entry SET reason_id = 0").ok());
}

TEST_F(PostgresLedgerTest, ReconcileDetectsADirectBalanceUpdate)
{
  fund(1, 100);
  const test::TestConnection direct = db_->connect();
  ASSERT_TRUE(direct.connection) << direct.error;
  EXPECT_TRUE(pg::execute(*direct.connection, "UPDATE ledger_account SET balance = balance + 1000 WHERE type_id = 1").ok());
  const ReconcileReport report = reconcile();
  EXPECT_FALSE(isClean(report));

  const bool balanceBroken = std::any_of(report.violations().begin(),
                                         report.violations().end(),
                                         [](const Violation& violation) noexcept
                                         {
                                           return violation.invariant().value() == "I2";
                                         });

  EXPECT_TRUE(balanceBroken) << test::findingsText(report);
}

TEST_F(PostgresLedgerTest, PostInTransactionIsAtomicWithTheCallersOwnRows)
{
  fund(1, 100);
  const test::TestConnection connected = db_->connect();
  ASSERT_TRUE(connected.connection) << connected.error;
  sqlpp::postgresql::connection& caller = *connected.connection;
  pg::execute(caller, "CREATE TABLE payment_tx (uuid VARCHAR(36) PRIMARY KEY, state VARCHAR(32))");

  pg::execute(caller, "BEGIN");
  pg::execute(caller, "INSERT INTO payment_tx VALUES ('w1', 'requested')");
  {
    const std::unique_ptr<StorageTx> transaction = pg::PostgresStorage::join(caller);
    ASSERT_TRUE(transaction);
    const PostingOutcome posted = ledger_->postInTransaction(*transaction, p2pSpec(1, 2, 10, "w1:requested"));
    ASSERT_EQ(posted.result(), PostingResult::Posted) << test::refusalWords(posted);
    EXPECT_FALSE(transaction->commit().ok()) << "the caller owns the transaction";
  }

  pg::execute(caller, "ROLLBACK");
  EXPECT_EQ(reads().getBalance(availableAccount(2)), 0);
  EXPECT_EQ(paymentRows(caller), 0);

  pg::execute(caller, "BEGIN");
  pg::execute(caller, "INSERT INTO payment_tx VALUES ('w1', 'requested')");
  {
    const std::unique_ptr<StorageTx> transaction = pg::PostgresStorage::join(caller);
    ASSERT_TRUE(transaction);
    ASSERT_EQ(ledger_->postInTransaction(*transaction, p2pSpec(1, 2, 10, "w1:requested")).result(), PostingResult::Posted);
  }

  pg::execute(caller, "COMMIT");
  EXPECT_EQ(reads().getBalance(availableAccount(2)), 10);
  EXPECT_EQ(paymentRows(caller), 1);
}

// Differential test: the PostgreSQL storage reproduces the in-memory oracle exactly.
TEST_F(PostgresLedgerTest, SameOperationsSameBalancesAsInMemoryOracle)
{
  for (const std::uint32_t seed : {3u, 11u})
  {
    const test::CreatedTestDb created = test::PostgresTestDb::create();
    ASSERT_TRUE(created.db) << created.unavailable;
    ASSERT_FALSE(created.db->error()) << created.db->error()->message();
    const std::shared_ptr<pg::PostgresStorage> storage = created.db->getStorage();
    Ledger onPostgres(catalog_, storage, test::testOptions());
    test::MemoryLedger oracle;

    test::Scenario onPostgresScenario(onPostgres, seed);
    test::Scenario oracleScenario(oracle.ledger, seed);
    const test::ScenarioStats onPostgresStats = onPostgresScenario.run(400);
    const test::ScenarioStats oracleStats     = oracleScenario.run(400);
    EXPECT_EQ(onPostgresStats.results, oracleStats.results) << "seed " << seed;
    // Accounts created by rolled-back entries exist in neither; the rest must match exactly.
    EXPECT_EQ(snapshot(*storage), snapshot(*oracle.storage)) << "seed " << seed;
    Reconciler reconciler(*catalog_, *storage, *storage);
    const ReconcileReport report = reconciler.run(test::testReconcileOptions());
    EXPECT_TRUE(isClean(report)) << test::findingsText(report);
  }
}

TEST_F(PostgresLedgerTest, ConcurrentTransfersConserveMoneyUnderDeadlocks)
{
  constexpr std::uint64_t kPlayers = 10;
  for (std::uint64_t player = 1; player <= kPlayers; ++player)
  {
    fund(player, 10'000);
  }

  std::atomic<std::uint32_t> posted{0};
  std::atomic<std::uint32_t> gaveUp{0};
  std::vector<std::thread> threads;
  for (std::uint32_t t = 0; t < 16; ++t)
  {
    threads.emplace_back(
      [this, &posted, &gaveUp, t]() noexcept
      {
        std::mt19937 random(t + 100);
        for (std::uint32_t i = 0; i < 150; ++i)
        {
          // Multi-transfer entries over random accounts provoke lock-order conflicts.
          std::vector<TransferLine> transfers;
          for (std::uint32_t k = 0; k < 3; ++k)
          {
            const std::uint64_t from = random() % kPlayers + 1;
            const std::uint64_t to   = random() % kPlayers + 1;
            if (from != to)
            {
              transfers.push_back(
                must(operations::transfer(availableAccount(from), availableAccount(to), asCents(static_cast<std::int64_t>(random() % 20) + 1))));
            }
          }

          if (transfers.empty())
          {
            continue;
          }

          const PostingResult result = ledger_
                                         ->post(must(operations::getJournalEntrySpec({
                                           .operation_id      = LedgerOperation::P2pTransferred,
                                           .operation_version = version1(),
                                           .reason_id         = UpdateBalanceReason::TransferMoneyP2P,
                                           .transfers         = transfers,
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

  for (std::thread& thread : threads)
  {
    thread.join();
  }

  std::int64_t total = 0;
  for (std::uint64_t player = 1; player <= kPlayers; ++player)
  {
    total += reads().getBalance(availableAccount(player)).value();
  }

  EXPECT_EQ(total, static_cast<std::int64_t>(kPlayers) * 10'000);
  EXPECT_GT(posted.load(), 2000u);
  EXPECT_EQ(gaveUp.load(), 0u);
  const ReconcileReport report = reconcile();
  EXPECT_TRUE(isClean(report)) << test::findingsText(report);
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
        const PostingResult result = ledger_->post(p2pSpec(1, 2, 7, "the-same-webhook")).result();
        if (result == PostingResult::Posted)
        {
          ++posted;
        }

        if (result == PostingResult::AlreadyPosted)
        {
          ++already;
        }
      });
  }

  for (std::thread& thread : threads)
  {
    thread.join();
  }

  EXPECT_EQ(posted.load(), 1u);
  EXPECT_EQ(already.load(), 11u);
  EXPECT_EQ(reads().getBalance(availableAccount(2)), 7);
}

// Twelve rollback callbacks of the same bet, each with its own id, at once: the check that the bet
// wasn't rolled back already runs under the account locks, so the stake comes back exactly once.
TEST_F(PostgresLedgerTest, ConcurrentRollbacksOfOneBetReturnTheStakeOnce)
{
  fund(1, 1000);

  const PostingOutcome bet = ledger_->post(LedgerService::planCasinoBetPlaced(
    test::request<CasinoBetPlacedValidator>(roundJson("agg", "r1", "b1", UpdateBalanceReason::CasinoBet) + R"(,"stake":)" + fundsJson(kEur, 300) + "}")));

  ASSERT_EQ(bet.result(), PostingResult::Posted) << test::refusalWords(bet);
  ASSERT_TRUE(bet.journal_entry_id());
  const JournalEntryId betEntry = *bet.journal_entry_id();

  const RolledBack stake = test::make<RolledBackValidator>({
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
        const CasinoRolledBack request =
          test::request<CasinoRolledBackValidator>(roundJson("agg", "r1", "rb" + std::to_string(t), UpdateBalanceReason::CasinoRollback) +
                                                   R"(,"money_config":)" + moneyJson(kEur) + R"(,"target_tx_ids":["b1"]})");

        const PostingResult result = ledger_->post(LedgerService::planCasinoRolledBack(request, {stake}, {betEntry})).result();
        if (result == PostingResult::Posted)
        {
          ++posted;
        }

        if (result == PostingResult::PreconditionFailed)
        {
          ++refused;
        }
      });
  }

  for (std::thread& thread : threads)
  {
    thread.join();
  }

  EXPECT_EQ(posted.load(), 1u);
  EXPECT_EQ(refused.load(), 11u);
  EXPECT_EQ(reads().getBalance(availableAccount(1)), 1000);
  const ReconcileReport report = reconcile();
  EXPECT_TRUE(isClean(report)) << test::findingsText(report);
}

TEST_F(PostgresLedgerTest, ConcurrentLazyAccountCreation)
{
  // Many threads create the same new accounts at once (first buy-in at a new table).
  for (std::uint64_t player = 1; player <= 8; ++player)
  {
    fund(player, 100);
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
          const Result<JournalEntrySpec> credit = LedgerService::planPromoCredited(test::request<PromoCreditedValidator>(
            R"({"player_id":)" + std::to_string(t + 1) + R"(,"idempotency_key":"c)" + std::to_string(t) + ":" + std::to_string(i) +
            R"(","reason_id":19,"campaign_id":"same-new-campaign","funds":)" + fundsJson(kEur, 1) + "}"));

          if (ledger_->post(credit).result() == PostingResult::Posted)
          {
            ++posted;
          }
        }
      });
  }

  for (std::thread& thread : threads)
  {
    thread.join();
  }

  EXPECT_EQ(posted.load(), 80u);
  EXPECT_EQ(reads().getBalance(operations::getHouseBonusExpenseAccount(kEur, strong<ledger_api::ExternalRefId>("same-new-campaign"))), -80);
}

TEST_F(PostgresLedgerTest, ConcurrentBonusBetsNeverSpendMoreThanThePlayerHas)
{
  using namespace operations::casino;
  fund(1, 300);
  const std::string deposit = test::uuid(1);
  ASSERT_EQ(ledger_
              ->post(LedgerService::planCasinoDepositReserved(
                test::request<CasinoDepositReservedValidator>(R"({"player_id":1,"deposit_id":")" + deposit + R"(","funds":)" + fundsJson(kEur, 200) + "}")))
              .result(),
            PostingResult::Posted);
  ASSERT_EQ(ledger_
              ->post(LedgerService::planCasinoBonusActivated(
                test::request<CasinoBonusActivatedValidator>(R"({"player_id":1,"bonus_id":"bonus-x","deposit_id":")" + deposit + R"(","money_config":)" +
                                                             moneyJson(kEur) + R"(,"cashout_cap":)" + fundsJson(kEur, 2000) + "}")))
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
          ledger_->post(LedgerService::planCasinoBetPlaced(test::request<CasinoBetPlacedValidator>(
            roundJson("slotegrator", "r", "c" + std::to_string(t) + "-" + std::to_string(i), UpdateBalanceReason::CasinoBet, "bonus-x") + R"(,"stake":)" +
            fundsJson(kEur, 5) + "}")));
        }
      });
  }

  for (std::thread& thread : threads)
  {
    thread.join();
  }

  // 80 bets of 5 against 300 (200 of it the bonus's deposit): 60 post, the deposit first.
  std::int64_t clearing = 0; // the aggregator's balance: the sum of its shards (every bet here is round r, one shard)
  for (const Account& shardAccount : test::aggregatorClearingAccounts("slotegrator"))
  {
    clearing += reads().getBalance(shardAccount).value();
  }

  EXPECT_EQ(clearing, 300);
  EXPECT_EQ(reads().getBalance(operations::getPlayerBonusDepositAccount(strong<ledger_api::PlayerId>(1), kEur, strong<ledger_api::ExternalRefId>("bonus-x"))),
            0);
  EXPECT_EQ(reads().getBalance(availableAccount(1)), 0);
  const ReconcileReport report = reconcile();
  EXPECT_TRUE(isClean(report)) << test::findingsText(report);
}
