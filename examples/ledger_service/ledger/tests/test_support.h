#pragma once

// Shared test helpers: a ledger over in-memory storage, and (with PostgreSQL) a throwaway database
// with the service's migrations applied.

#include "ledger/engine/ledger.h"
#include "ledger/reconcile/reconciler.h"
#include "ledger/storage/memory_storage.h"
#include "ledger/templates/casino.h"
#include "ledger/templates/chart.h"
#include "ledger/templates/common.h"
#include "ledger/templates/other.h"
#include "ledger/templates/payments.h"
#include "ledger/templates/poker.h"

#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <string>

#include <gtest/gtest.h>

#ifdef LEDGER_WITH_POSTGRES
#include "ledger/storage/postgres_storage.h"

#include <algorithm>
#include <filesystem>
#include <mutex>
#include <unistd.h>
#include <vector>

#include <sqlpp11/postgresql/postgresql.h>
#endif

namespace ledger::test
{

inline const Unit kEur{
  .moneyType = MoneyType::RealMoney,
  .currency  = Currency::EUR,
};
inline const Unit kUsd{
  .moneyType = MoneyType::RealMoney,
  .currency  = Currency::USD,
};
inline const Unit kPlay{
  .moneyType = MoneyType::PlayMoney,
  .currency  = Currency::PlayMoneyChip,
};

inline templates::Meta meta(UpdateBalanceReason reason = UpdateBalanceReason::Initial)
{
  return templates::Meta{
    .service = "test",
    .reason  = reason,
  };
}

inline templates::Meta staff(UpdateBalanceReason reason = UpdateBalanceReason::ManualBalanceEdit)
{
  return templates::Meta{
    .service = "test",
    .reason  = reason,
    .actor   = "admin:7",
    .comment = "support ticket 42",
  };
}

// A read's value; a failed read fails the test.
template<class T>
T read(const ReadResult<T>& r)
{
  EXPECT_TRUE(r.ok()) << (r.failure ? r.failure->message : "");
  return r.value;
}

// The ledger's reads, checked: what the tests compare.
struct Reads
{
  const Ledger& ledger;
  Amount balance(const AccountKey& key) const
  {
    return read(ledger.balanceOf(key));
  }
  std::optional<AccountBalance> account(const AccountKey& key) const
  {
    return read(ledger.account(key));
  }
  std::optional<JournalEntryRecord> entry(JournalEntryId id) const
  {
    return read(ledger.entry(id));
  }
  std::vector<JournalEntryRecord> entriesByLink(const Link& link) const
  {
    return read(ledger.entriesByLink(link));
  }
  std::vector<AccountBalance> balancesOf(OwnerType ownerType, OwnerId owner, std::optional<Unit> unit = std::nullopt) const
  {
    return read(ledger.balancesOf(ownerType, owner, unit));
  }
  std::optional<JournalEntryId> latestEntryOf(OwnerId owner, AccountType type, JournalTemplate templ) const
  {
    return read(ledger.latestEntryOf(owner, type, templ));
  }
};

struct MemoryLedger
{
  std::shared_ptr<Catalog> catalog       = chart::standardCatalog();
  std::shared_ptr<MemoryStorage> storage = std::make_shared<MemoryStorage>();
  Ledger ledger{catalog, storage};

  Amount available(OwnerId p, Unit u = kEur) const
  {
    return balance(chart::playerKey(AccountType::PlayerAvailable, p, u));
  }
  Amount balance(const AccountKey& key) const
  {
    return Reads{ledger}.balance(key);
  }
  std::optional<AccountBalance> account(const AccountKey& key) const
  {
    return Reads{ledger}.account(key);
  }
  std::optional<JournalEntryRecord> entry(JournalEntryId id) const
  {
    return Reads{ledger}.entry(id);
  }
  std::vector<JournalEntryRecord> entriesByLink(const Link& link) const
  {
    return Reads{ledger}.entriesByLink(link);
  }
  std::vector<AccountBalance> balancesOf(OwnerType ownerType, OwnerId owner, std::optional<Unit> unit = std::nullopt) const
  {
    return Reads{ledger}.balancesOf(ownerType, owner, unit);
  }
  std::optional<JournalEntryId> latestEntryOf(OwnerId owner, AccountType type, JournalTemplate templ) const
  {
    return Reads{ledger}.latestEntryOf(owner, type, templ);
  }
  // Credits a player through the opening-balance template.
  void fund(OwnerId p, Amount amount, Unit u = kEur)
  {
    const auto out = ledger.post(templates::ops::openingBalance(meta(),
                                                                chart::playerKey(AccountType::PlayerAvailable, p, u),
                                                                Funds{
                                                                  .unit   = chart::playerKey(AccountType::PlayerAvailable, p, u).unit,
                                                                  .amount = amount,
                                                                },
                                                                "fund:" + std::to_string(p) + ":" + std::to_string(++fundSeq_)));
    EXPECT_EQ(out.result, PostingResult::Posted) << "fund failed: " << out.message;
  }
  ReconcileReport reconcile()
  {
    Reconciler r(*catalog, *storage);
    return r.run();
  }

private:
  std::uint64_t fundSeq_ = 0;
};

inline std::string describe(const ReconcileReport& r)
{
  std::string s;
  for (const auto& v : r.violations)
  {
    s += v.invariant + " #" + std::to_string(v.subject) + ": " + v.message + "\n";
  }
  return s;
}

#ifdef LEDGER_WITH_POSTGRES
inline std::string env(const char* name, const char* fallback)
{
  const char* v = std::getenv(name);
  return std::string(v ? v : fallback);
}

inline std::shared_ptr<sqlpp::postgresql::connection_config> postgresConfig(const std::string& database)
{
  auto c      = std::make_shared<sqlpp::postgresql::connection_config>();
  c->host     = env("LEDGER_TEST_POSTGRES_HOST", "127.0.0.1");
  c->port     = static_cast<std::uint32_t>(std::stoul(env("LEDGER_TEST_POSTGRES_PORT", "5432")));
  c->user     = env("LEDGER_TEST_POSTGRES_USER", "postgres");
  c->password = env("LEDGER_TEST_POSTGRES_PASSWORD", "");
  c->dbname   = database;
  return c;
}

inline bool postgresEnabled()
{
  const char* v = std::getenv("LEDGER_TEST_POSTGRES");
  return !v || std::string(v) != "0";
}

inline bool postgresRequired()
{
  const char* v = std::getenv("LEDGER_TEST_POSTGRES_REQUIRED");
  return v && std::string(v) == "1";
}

// Connections to one database, handed out as the storage's leases (what boxpp's pool is in the
// service). Grows on demand: the concurrency tests use one connection per thread.
class TestPool : public std::enable_shared_from_this<TestPool>
{
public:
  explicit TestPool(std::shared_ptr<sqlpp::postgresql::connection_config> config) : config_(std::move(config))
  {
  }

  pg::Lease acquire()
  {
    std::unique_ptr<sqlpp::postgresql::connection> c;
    {
      std::lock_guard lock(mutex_);
      if (!idle_.empty())
      {
        c = std::move(idle_.back());
        idle_.pop_back();
      }
    }
    if (!c)
    {
      c = std::make_unique<sqlpp::postgresql::connection>(config_);
    }
    auto* raw = c.release();
    auto self = shared_from_this();
    return pg::Lease{raw,
                     std::shared_ptr<void>(raw,
                                           [self](void* p)
                                           {
                                             self->release(static_cast<sqlpp::postgresql::connection*>(p));
                                           })};
  }

  pg::ConnectionSource source()
  {
    auto self = shared_from_this();
    return [self]
    {
      return self->acquire();
    };
  }

private:
  void release(sqlpp::postgresql::connection* c)
  {
    std::lock_guard lock(mutex_);
    idle_.emplace_back(c);
  }

  std::shared_ptr<sqlpp::postgresql::connection_config> config_;
  std::mutex mutex_;
  std::vector<std::unique_ptr<sqlpp::postgresql::connection>> idle_;
};

// A fresh database with the service's migrations (db/ledger/migrations) applied, the way dbmate
// applies them; dropped in the destructor.
class PostgresTestDb
{
public:
  // Connecting is sqlpp11's and throws when the server isn't there (the caller decides whether that
  // skips or fails); a statement that fails is kept in failure().
  PostgresTestDb()
    : name_("ledger_test_" + std::to_string(::getpid()) + "_" + std::to_string(counter_++))
    , admin_(std::make_unique<sqlpp::postgresql::connection>(postgresConfig(env("LEDGER_TEST_POSTGRES_ADMIN_DATABASE", "postgres"))))
  {
    keep(pg::execute(*admin_, "DROP DATABASE IF EXISTS " + name_ + " WITH (FORCE)"));
    keep(pg::execute(*admin_, "CREATE DATABASE " + name_));
    const auto c = connect();
    std::vector<std::string> files;
    for (const auto& f : std::filesystem::directory_iterator(LEDGER_MIGRATIONS_DIR))
    {
      files.push_back(f.path().string());
    }
    std::sort(files.begin(), files.end());
    for (const auto& f : files)
    {
      keep(pg::applyMigrationFile(*c, f));
    }
  }
  const StorageStatus& failure() const
  {
    return failure_;
  }
  ~PostgresTestDb()
  {
    if (std::getenv("LEDGER_TEST_KEEP_DB") == nullptr)
    {
      pg::execute(*admin_, "DROP DATABASE IF EXISTS " + name_ + " WITH (FORCE)");
    }
  }

  std::unique_ptr<sqlpp::postgresql::connection> connect() const
  {
    return std::make_unique<sqlpp::postgresql::connection>(postgresConfig(name_));
  }
  std::shared_ptr<pg::PostgresStorage> storage() const
  {
    auto pool = std::make_shared<TestPool>(postgresConfig(name_));
    return std::make_shared<pg::PostgresStorage>(pool->source());
  }
  const std::string& name() const
  {
    return name_;
  }

private:
  void keep(const StorageStatus& status)
  {
    if (status && !failure_)
    {
      failure_ = status;
    }
  }

  static inline std::atomic<std::uint32_t> counter_{0};
  std::string name_;
  std::unique_ptr<sqlpp::postgresql::connection> admin_;
  StorageStatus failure_;
};
#endif

} // namespace ledger::test
