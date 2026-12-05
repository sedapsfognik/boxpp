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
#include <cstdlib>
#include <memory>
#include <string>

#ifdef LEDGER_WITH_POSTGRES
#include "ledger/storage/postgres_storage.h"

#include <sqlpp11/postgresql/postgresql.h>

#include <algorithm>
#include <filesystem>
#include <mutex>
#include <vector>

#include <unistd.h>
#endif

namespace ledger::test
{

inline const Unit kEur{ 1, 978 };
inline const Unit kUsd{ 1, 840 };
inline const Unit kPlay{ 2, 0 };

inline templates::Meta meta(ReasonCode reason = 1)
{
  templates::Meta m;
  m.service = "test";
  m.reason  = reason;
  return m;
}

inline templates::Meta staff(ReasonCode reason = 2)
{
  templates::Meta m = meta(reason);
  m.actor           = "admin:7";
  m.comment         = "support ticket 42";
  return m;
}

struct MemoryLedger
{
  std::shared_ptr<Catalog> catalog       = chart::standardCatalog();
  std::shared_ptr<MemoryStorage> storage = std::make_shared<MemoryStorage>();
  Ledger ledger{ catalog, storage };

  Amount available(OwnerId p, Unit u = kEur) const
  {
    return ledger.balanceOf(chart::playerKey(chart::acct::PlayerAvailable, p, u));
  }
  // Credits a player through the opening-balance template.
  void fund(OwnerId p, Amount amount, Unit u = kEur)
  {
    JournalEntrySpec s = templates::makeSpec(chart::tpl::OpeningBalance, meta());
    s.idempotencyKey   = "fund:" + std::to_string(p) + ":" + std::to_string(++fundSeq_);
    s.transfers.push_back(
      TransferSpec{ chart::houseKey(chart::acct::MigrationOpening, u), chart::playerKey(chart::acct::PlayerAvailable, p, u), amount, std::nullopt });
    auto out = ledger.post(s);
    if (out.result != PostResult::Posted)
      throw std::runtime_error("fund failed: " + out.message);
  }
  ReconcileReport reconcile()
  {
    Reconciler r(*catalog, *storage);
    return r.run();
  }

private:
  int fundSeq_ = 0;
};

inline std::string describe(const ReconcileReport& r)
{
  std::string s;
  for (const auto& v : r.violations)
    s += v.invariant + " #" + std::to_string(v.subject) + ": " + v.message + "\n";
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
      c = std::make_unique<sqlpp::postgresql::connection>(config_);
    auto* raw = c.release();
    auto self = shared_from_this();
    return pg::Lease{ raw, std::shared_ptr<void>(raw, [self](void* p) { self->release(static_cast<sqlpp::postgresql::connection*>(p)); }) };
  }

  pg::ConnectionSource source()
  {
    auto self = shared_from_this();
    return [self] { return self->acquire(); };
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
  PostgresTestDb()
  {
    static std::atomic<int> counter{ 0 };
    name_  = "ledger_test_" + std::to_string(::getpid()) + "_" + std::to_string(counter++);
    admin_ = std::make_unique<sqlpp::postgresql::connection>(postgresConfig(env("LEDGER_TEST_POSTGRES_ADMIN_DATABASE", "postgres")));
    pg::execute(*admin_, "DROP DATABASE IF EXISTS " + name_ + " WITH (FORCE)");
    pg::execute(*admin_, "CREATE DATABASE " + name_);
    auto c = connect();
    std::vector<std::string> files;
    for (const auto& f : std::filesystem::directory_iterator(LEDGER_MIGRATIONS_DIR))
      files.push_back(f.path().string());
    std::sort(files.begin(), files.end());
    for (const auto& f : files)
      pg::applyMigrationFile(*c, f);
  }
  ~PostgresTestDb()
  {
    try
    {
      if (std::getenv("LEDGER_TEST_KEEP_DB") == nullptr)
        pg::execute(*admin_, "DROP DATABASE IF EXISTS " + name_ + " WITH (FORCE)");
    }
    catch (...)
    {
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
  std::string name_;
  std::unique_ptr<sqlpp::postgresql::connection> admin_;
};
#endif

} // namespace ledger::test
