#pragma once

// Shared test helpers: a ledger over in-memory storage, and (with PostgreSQL) a throwaway database
// with the service's migrations applied.

#include "ledger/engine/ledger.h"
#include "ledger/reconcile/reconciler.h"
#include "ledger/storage/memory_storage.h"
#include "ledger/storage/rows.h"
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
#include <optional>
#include <string>
#include <vector>

#include <boxpp/adapters/json/nlohmann/nlohmann_reader.hpp>
#include <boxpp/fatal.hpp>
#include <boxpp/safe.hpp>
#include <gtest/gtest.h>

#ifdef LEDGER_WITH_POSTGRES
#include "ledger/storage/postgres_storage.h"

#include <algorithm>
#include <charconv>
#include <exception>
#include <filesystem>
#include <mutex>
#include <unistd.h>
#include <vector>

#include <sqlpp11/postgresql/postgresql.h>

#include <system_error>
#endif

namespace ledger::test
{

// A request model from its JSON, exactly as a client sends it: request<BalanceAdjustedValidator>(
// R"({"player_id":1,…})"). The templates take request models, so a test states its input on the
// wire. JSON the model refuses is a bug in the test: it stops at once, with the reason.
template<class Validator>
auto request(const std::string& json) noexcept
{
  const auto made = Validator::template create<boxpp::NlohmannJsonReader>(json);
  if (!made.model)
  {
    boxpp::fatal("test request refused: " + made.error.value_or("?") + " in " + json);
  }
  return *made.model;
}

// A request's money in JSON: a MoneyConfig of `unit`, and Funds (any amount type: Funds,
// FundsOrZero, FundsChange, SignedFunds) of `amount` in it.
inline std::string moneyJson(const Unit& unit)
{
  return R"({"money_type_id":)" + std::to_string(ledger_api::toInt(unit.moneyType)) + R"(,"currency_id":)" + std::to_string(ledger_api::toInt(unit.currency)) +
         "}";
}

inline std::string fundsJson(const Unit& unit, const Amount amount)
{
  return R"({"money_type_id":)" + std::to_string(ledger_api::toInt(unit.moneyType)) + R"(,"currency_id":)" + std::to_string(ledger_api::toInt(unit.currency)) +
         R"(,"amount":)" + std::to_string(amount) + "}";
}

// A uuid (a payment's transaction_id, a casino deposit_id) numbered `n`: the same n, the same uuid.
inline std::string uuid(const std::uint64_t n)
{
  const std::string digits = std::to_string(n);
  return "00000000-0000-4000-8000-" + std::string(digits.size() < 12 ? 12 - digits.size() : 0, '0') + digits;
}

// A transfer's group ref; text its type refuses is a bug in the test: it stops at once.
inline ledger_api::GroupRef groupRef(const std::string& text)
{
  const auto made = ledger_api::GroupRef::create(text);
  if (!made.value)
  {
    boxpp::fatal("test group ref refused: " + made.error.value_or("?") + " in " + text);
  }
  return *made.value;
}

// Checked access in tests (no subscript, .at() or front(): the no-crash policy covers tests too).
// Element `index`, or a failed expectation and a default value when there is none.
template<class Container>
typename Container::value_type itemAt(const Container& c, const std::uint64_t index)
{
  const auto* const item = boxpp::elementAt(c, index);
  EXPECT_TRUE(item != nullptr) << "no element " << index << " (size " << c.size() << ")";
  return item ? *item : typename Container::value_type{};
}

// Element `index` of a vector of models (which have no default value), or a failed expectation and
// nullptr when there is none.
template<class T>
const T* modelAt(const std::vector<T>& c, const std::uint64_t index)
{
  const auto* const item = boxpp::elementAt(c, index);
  EXPECT_TRUE(item != nullptr) << "no element " << index << " (size " << c.size() << ")";
  return item;
}

// An optional strong value's plain value (a model's optional field, as the tests compare it).
template<class T>
std::optional<typename T::value_type> plain(const std::optional<T>& v)
{
  return v ? std::optional<typename T::value_type>(v->value()) : std::nullopt;
}

// A stored entry's template and version.
inline TemplateRef templOf(const JournalEntryData& e)
{
  return TemplateRef{
    .id      = e.template_id(),
    .version = e.template_version().value(),
  };
}

// A stored entry's id, or a failed expectation and 0 when there is no entry.
inline JournalEntryId idOf(const JournalEntryData::CPtr& e)
{
  EXPECT_TRUE(e != nullptr) << "no entry";
  return e ? e->id().value() : 0;
}

// The value under `key`, or a failed expectation and a default value when there is none.
template<class Map>
typename Map::mapped_type valueOf(const Map& m, const typename Map::key_type& key)
{
  const auto* const value = boxpp::valueAt(m, key);
  EXPECT_TRUE(value != nullptr) << "no such key";
  return value ? *value : typename Map::mapped_type{};
}

// A count kept in a map: the value under `key`, 0 when there is none.
template<class Map>
typename Map::mapped_type countOf(const Map& m, const typename Map::key_type& key)
{
  const auto* const value = boxpp::valueAt(m, key);
  return value ? *value : typename Map::mapped_type{};
}

// An account's status, nullopt when there is no such account.
inline std::optional<AccountStatus> statusOf(const std::optional<AccountBalance>& account)
{
  return account ? std::optional<AccountStatus>(account->status) : std::nullopt;
}

// A catalog's first error, for a failure message.
inline std::string firstError(const Catalog& c)
{
  const auto* const error = boxpp::firstOf(c.errors());
  return error ? *error : std::string();
}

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

  JournalEntryData::CPtr entry(JournalEntryId id) const
  {
    return read(ledger.entry(id));
  }

  std::vector<JournalEntryData::CPtr> entriesByLink(const Link& link) const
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

  JournalEntryData::CPtr entry(JournalEntryId id) const
  {
    return Reads{ledger}.entry(id);
  }

  std::vector<JournalEntryData::CPtr> entriesByLink(const Link& link) const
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
    const auto out = ledger.post(templates::balance::opened(meta(),
                                                            chart::playerKey(AccountType::PlayerAvailable, p, u),
                                                            ledger::Funds{
                                                              .unit   = u,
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

// LEDGER_TEST_POSTGRES_PORT, 5432 when it is unset or not a port.
inline std::uint32_t postgresPort()
{
  const std::string text = env("LEDGER_TEST_POSTGRES_PORT", "5432");
  std::uint32_t port     = 0;
  const auto [end, ec]   = std::from_chars(text.data(), text.data() + text.size(), port);
  return ec == std::errc() && end == text.data() + text.size() && port > 0 && port <= 65535 ? port : 5432;
}

inline std::shared_ptr<sqlpp::postgresql::connection_config> postgresConfig(const std::string& database)
{
  auto c      = std::make_shared<sqlpp::postgresql::connection_config>();
  c->host     = env("LEDGER_TEST_POSTGRES_HOST", "127.0.0.1");
  c->port     = postgresPort();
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

// A connection to a database, or why there is none (the server isn't there).
struct Connected
{
  std::unique_ptr<sqlpp::postgresql::connection> conn = nullptr;
  std::string error                                   = {};
};

// Connecting is sqlpp11's, which throws: the one place the tests catch it.
inline Connected connectTo(const std::string& database)
{
  try // nothrow: sqlpp11
  {
    return Connected{
      .conn  = std::make_unique<sqlpp::postgresql::connection>(postgresConfig(database)),
      .error = {},
    };
  }
  catch (const std::exception& e)
  {
    return Connected{
      .conn  = nullptr,
      .error = e.what(),
    };
  }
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
      if (auto* const last = boxpp::lastOf(idle_))
      {
        c = std::move(*last);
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

class PostgresTestDb;

// A fresh database, or why there is none: the server isn't there (the caller decides whether that
// skips or fails).
struct CreatedTestDb
{
  std::unique_ptr<PostgresTestDb> db = nullptr;
  std::string unavailable            = {};
};

// A fresh database with the service's migrations (db/ledger/migrations) applied, the way dbmate
// applies them; dropped in the destructor.
class PostgresTestDb
{
  // Only create() builds one (through std::make_unique, which needs a public constructor).
  struct ConstructKey
  {
    explicit ConstructKey() = default;
  };

public:
  PostgresTestDb(ConstructKey, std::unique_ptr<sqlpp::postgresql::connection> admin)
    : name_("ledger_test_" + std::to_string(::getpid()) + "_" + std::to_string(counter_++))
    , admin_(std::move(admin))
  {
  }

  // A statement that fails is kept in failure().
  static CreatedTestDb create()
  {
    auto admin = connectTo(env("LEDGER_TEST_POSTGRES_ADMIN_DATABASE", "postgres"));
    if (!admin.conn)
    {
      return CreatedTestDb{
        .db          = nullptr,
        .unavailable = admin.error,
      };
    }
    auto db = std::make_unique<PostgresTestDb>(ConstructKey{}, std::move(admin.conn));
    db->migrate();
    return CreatedTestDb{
      .db          = std::move(db),
      .unavailable = {},
    };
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

  Connected connect() const
  {
    return connectTo(name_);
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
  void migrate()
  {
    keep(pg::execute(*admin_, "DROP DATABASE IF EXISTS " + name_ + " WITH (FORCE)"));
    keep(pg::execute(*admin_, "CREATE DATABASE " + name_));
    const auto c = connect();
    if (!c.conn)
    {
      keep(storageFailure(StorageFault::Failed, "can't connect to " + name_ + ": " + c.error));
      return;
    }
    std::vector<std::string> files;
    std::error_code ec;
    for (std::filesystem::directory_iterator it(LEDGER_MIGRATIONS_DIR, ec), end; !ec && it != end; it.increment(ec))
    {
      files.push_back(it->path().string());
    }
    if (ec)
    {
      keep(storageFailure(StorageFault::Failed, std::string("can't list ") + LEDGER_MIGRATIONS_DIR + ": " + ec.message()));
      return;
    }
    std::sort(files.begin(), files.end());
    for (const auto& f : files)
    {
      keep(pg::applyMigrationFile(*c.conn, f));
    }
  }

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
