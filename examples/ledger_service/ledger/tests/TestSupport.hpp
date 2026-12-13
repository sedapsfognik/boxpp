#pragma once

// Shared test helpers: values and models in one expression (a refusal stops the test binary: it is a
// bug in the test), a ledger over in-memory storage, and (with PostgreSQL) a throwaway database with
// the service's migrations applied. Everything the ledger takes and answers is a generated model, so
// a test builds one the way the code does: a request from its JSON (request<V>), any other model
// from designated initialisers (make<V>({.field = …})), a strong value with strong<T>(raw).

#include "AccountBalanceValidator.hpp"
#include "FundsValidator.hpp"
#include "JournalEntryDataValidator.hpp"
#include "LedgerOptionsValidator.hpp"
#include "ledger/engine/Ledger.hpp"
#include "ledger/reconcile/Reconciler.hpp"
#include "ledger/storage/MemoryStorage.hpp"
#include "ledger/templates/Accounts.hpp"
#include "ledger/templates/Chart.hpp"
#include "ledger/templates/Common.hpp"
#include "ledger/templates/casino/CasinoTemplates.hpp"
#include "ledger/templates/other/OtherTemplates.hpp"
#include "ledger/templates/payments/PaymentsTemplates.hpp"
#include "ledger/templates/poker/PokerTemplates.hpp"

#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/Fatal.hpp>
#include <boxpp/adapters/json/NlohmannJsonReader.hpp>
#include <gtest/gtest.h>

#include <type_traits>

#ifdef LEDGER_WITH_POSTGRES
#include "ledger/storage/PostgresStorage.hpp"

#include <algorithm>
#include <charconv>
#include <exception>
#include <filesystem>
#include <mutex>
#include <unistd.h>

#include <sqlpp11/postgresql/postgresql.h>

#include <system_error>
#endif

namespace ledger::test
{

using ledger_api::PlayerId;

// --- Values and models --------------------------------------------------------------------------

// The model a validator builds.
template<class Validator>
using ModelOf = std::decay_t<decltype(*std::declval<typename Validator::CreateResult>().model)>;

// A request model from its JSON, exactly as a client sends it: request<BalanceAdjustedValidator>(
// R"({"player_id":1,…})"). JSON the model refuses is a bug in the test: it stops at once, with the
// reason.
template<class Validator>
ModelOf<Validator> request(const std::string& json) noexcept
{
  const auto made = Validator::template create<boxpp::NlohmannJsonReader>(json);
  if (!made.model)
  {
    boxpp::fatal("test request refused: " + made.error.value_or("?") + " in " + json);
  }
  return *made.model;
}

// Any model from its fields: make<DepositExtrasValidator>({.house_absorbed_fee = funds(kEur, 3)}).
template<class Validator>
ModelOf<Validator> make(const typename ModelOf<Validator>::Fields& fields) noexcept
{
  return certain(Validator::create(fields), "test model");
}

// A strong value from its raw value: strong<PlayerId>(1), strong<GroupRef>("p0").
template<class T>
T strong(const typename T::value_type& raw) noexcept
{
  const auto made = T::create(raw);
  if (!made.value)
  {
    boxpp::fatal("test value refused: " + made.error.value_or("?"));
  }
  return *made.value;
}

// The value of what a builder that can refuse (templates::transfer of an Amount, spec, …) returned.
template<class T>
T must(const Result<T>& result) noexcept
{
  if (!result.value)
  {
    boxpp::fatal("test value refused: " + result.error);
  }
  return *result.value;
}

inline const MoneyConfig kEur  = templates::moneyConfigOf(MoneyType::RealMoney, Currency::EUR);
inline const MoneyConfig kUsd  = templates::moneyConfigOf(MoneyType::RealMoney, Currency::USD);
inline const MoneyConfig kPlay = templates::moneyConfigOf(MoneyType::PlayMoney, Currency::PlayMoneyChip);

// `amount` (at least 1) in `moneyConfig`.
inline Funds funds(const MoneyConfig& moneyConfig, const Amount amount) noexcept
{
  return make<FundsValidator>({
    .money_type_id = moneyConfig.money_type_id(),
    .currency_id   = moneyConfig.currency_id(),
    .amount        = strong<PositiveCents>(amount),
  });
}

// --- Accounts: a test names one through templates/accounts.h (templates::playerInPlayAccount(…)) ---

// Player `playerId`'s available money: the account the tests name most.
inline Account availableAccount(const std::uint64_t playerId, const MoneyConfig& moneyConfig = kEur) noexcept
{
  return templates::playerAvailableAccount(strong<PlayerId>(playerId), moneyConfig);
}

// Any account, whatever its shape: `type` owned by `ownerId` (0 for the house, a pool or a
// counterparty), with ref `ref`. For what no account builder makes: another catalog's account, or a
// shape the catalog refuses.
inline Account anyAccount(const AccountType type, const std::uint64_t ownerId, const MoneyConfig& moneyConfig = kEur, const std::string& ref = {}) noexcept
{
  return templates::account(type, strong<OwnerId>(ownerId), moneyConfig, strong<ledger_api::AccountRef>(ref));
}

// A hand-made journal entry (the engine's tests post what no template would): `amount` from player
// `from`'s available to `to`'s as a P2pTransferred, keyed `key` when there is one.
inline JournalEntrySpec
p2p(const std::uint64_t from, const std::uint64_t to, const Amount amount, const std::optional<std::string>& key = std::nullopt) noexcept
{
  return must(templates::spec({
    .template_id      = JournalTemplate::P2pTransferred,
    .template_version = chart::version1(),
    .reason_id        = UpdateBalanceReason::TransferMoneyP2P,
    .idempotency_key  = key ? std::optional<IdempotencyKey>(strong<IdempotencyKey>(*key)) : std::nullopt,
    .transfers        = {templates::transfer(availableAccount(from), availableAccount(to), strong<PositiveCents>(amount))},
  }));
}

// --- JSON of a request's money --------------------------------------------------------------------

// A MoneyConfig, and Funds (any amount type: Funds, FundsOrZero, FundsChange, SignedFunds) of
// `amount` in it.
inline std::string moneyJson(const MoneyConfig& moneyConfig) noexcept
{
  return R"({"money_type_id":)" + std::to_string(ledger_api::toInt(moneyConfig.money_type_id())) + R"(,"currency_id":)" +
         std::to_string(ledger_api::toInt(moneyConfig.currency_id())) + "}";
}

inline std::string fundsJson(const MoneyConfig& moneyConfig, const Amount amount) noexcept
{
  return R"({"money_type_id":)" + std::to_string(ledger_api::toInt(moneyConfig.money_type_id())) + R"(,"currency_id":)" +
         std::to_string(ledger_api::toInt(moneyConfig.currency_id())) + R"(,"amount":)" + std::to_string(amount) + "}";
}

// A uuid (a payment's transaction_id, a casino deposit_id) numbered `n`: the same n, the same uuid.
inline std::string uuid(const std::uint64_t n) noexcept
{
  const std::string digits = std::to_string(n);
  return "00000000-0000-4000-8000-" + std::string(digits.size() < 12 ? 12 - digits.size() : 0, '0') + digits;
}

// --- Checked access (no subscript, .at() or front(): the no-crash policy covers tests too) -------

// Element `index`, or a failed expectation and a default value when there is none.
template<class Container>
typename Container::value_type itemAt(const Container& c, const std::uint64_t index) noexcept
{
  const auto* const item = boxpp::elementAt(c, index);
  EXPECT_TRUE(item != nullptr) << "no element " << index << " (size " << c.size() << ")";
  return item ? *item : typename Container::value_type{};
}

// Element `index` of a vector of models (which have no default value), or a failed expectation and
// nullptr when there is none.
template<class T>
const T* modelAt(const std::vector<T>& c, const std::uint64_t index) noexcept
{
  const auto* const item = boxpp::elementAt(c, index);
  EXPECT_TRUE(item != nullptr) << "no element " << index << " (size " << c.size() << ")";
  return item;
}

// The value under `key`, or a failed expectation and a default value when there is none.
template<class Map>
typename Map::mapped_type valueOf(const Map& m, const typename Map::key_type& key) noexcept
{
  const auto* const value = boxpp::valueAt(m, key);
  EXPECT_TRUE(value != nullptr) << "no such key";
  return value ? *value : typename Map::mapped_type{};
}

// A count kept in a map: the value under `key`, 0 when there is none.
template<class Map>
typename Map::mapped_type countOf(const Map& m, const typename Map::key_type& key) noexcept
{
  const auto* const value = boxpp::valueAt(m, key);
  return value ? *value : typename Map::mapped_type{};
}

// An optional strong value's plain value (a model's optional field, as the tests compare it).
template<class T>
std::optional<typename T::value_type> plain(const std::optional<T>& v) noexcept
{
  return v ? std::optional<typename T::value_type>(v->value()) : std::nullopt;
}

// --- What the ledger answered ---------------------------------------------------------------------

// The balance a posting left on `account` (its Receipt's balances), or a failed expectation and
// nullopt when the posting didn't touch it.
inline std::optional<Amount> balanceAfter(const PostingOutcome& outcome, const Account& account) noexcept
{
  for (const auto& b : outcome.balances())
  {
    if (AccountBalanceValidator::toAccount(b) == account)
    {
      return b.balance().value();
    }
  }
  ADD_FAILURE() << "the posting left no balance on " << toText(account);
  return std::nullopt;
}

// A posting's refusal, for a failure message ("" when it went through).
inline std::string words(const PostingOutcome& outcome) noexcept
{
  return outcome.error() ? outcome.error()->value() : std::string();
}

// An account's status, nullopt when there is no such account.
inline std::optional<AccountStatus> statusOf(const std::optional<AccountData>& account) noexcept
{
  return account ? std::optional<AccountStatus>(account->status_id()) : std::nullopt;
}

// A catalog's first error, for a failure message.
inline std::string firstError(const Catalog& c) noexcept
{
  const auto* const error = boxpp::firstOf(c.errors());
  return error ? *error : std::string();
}

// A reconciliation's violations, one per line, for a failure message.
inline std::string describe(const ReconcileReport& r) noexcept
{
  std::string s;
  for (const auto& v : r.violations())
  {
    s += v.invariant().value() + " #" + std::to_string(v.subject()) + ": " + v.message().value() + "\n";
  }
  return r.error() ? s + "stopped: " + r.error()->value() + "\n" : s;
}

// --- The ledger, read and funded --------------------------------------------------------------------

// How the tests' engines run: posting as "test", `maxRetries` retries of a busy database.
inline LedgerOptions options(const std::uint32_t maxRetries = 5) noexcept
{
  return make<LedgerOptionsValidator>({
    .service     = strong<ServiceName>("test"),
    .max_retries = maxRetries,
  });
}

// A read's value; a failed read fails the test (and gives the type's empty value).
template<class T>
T read(const ReadResult<T>& r) noexcept
{
  EXPECT_TRUE(r.ok()) << (r.failure ? r.failure->message().value() : std::string("no value"));
  return r.value.value_or(T{});
}

// The ledger's reads, checked: what the tests compare.
struct Reads
{
  const Ledger& ledger;

  Amount balance(const Account& account) const noexcept
  {
    return read(ledger.balanceOf(account));
  }

  std::optional<AccountData> account(const Account& account) const noexcept
  {
    return read(ledger.account(account));
  }

  std::optional<JournalEntryData> journalEntry(const JournalEntryId& id) const noexcept
  {
    return read(ledger.journalEntry(id));
  }

  // The journal entry a posting wrote (or found: AlreadyPosted), or a failed expectation and nullopt
  // when it has none.
  std::optional<JournalEntryData> journalEntry(const PostingOutcome& outcome) const noexcept
  {
    EXPECT_TRUE(outcome.journal_entry_id().has_value()) << "no journal entry: " << ledger_api::toStringStd(outcome.result()) << " " << words(outcome);
    return outcome.journal_entry_id() ? journalEntry(*outcome.journal_entry_id()) : std::nullopt;
  }

  std::vector<JournalEntryData> journalEntriesByLink(const JournalEntryLink& link) const noexcept
  {
    return read(ledger.journalEntriesByLink(link));
  }

  std::vector<AccountData>
  balancesOf(const OwnerType ownerType, const std::uint64_t owner, const std::optional<MoneyConfig>& moneyConfig = std::nullopt) const noexcept
  {
    return read(ledger.balancesOf(ownerType, strong<OwnerId>(owner), moneyConfig));
  }

  std::optional<JournalEntryId> latestJournalEntryOf(const std::uint64_t owner, const AccountType type, const JournalTemplate templ) const noexcept
  {
    return read(ledger.latestJournalEntryOf(strong<OwnerId>(owner), type, templ));
  }
};

// Credits `amount` to `account` from house_opening_balance (balance::opened), keyed `key`: what a
// test funds a player with. A refusal fails the test.
inline void fund(Ledger& ledger, const Account& account, const Amount amount, const std::string& key) noexcept
{
  const auto out = ledger.post(templates::balance::opened(account, strong<PositiveCents>(amount), UpdateBalanceReason::Initial, strong<IdempotencyKey>(key)));
  EXPECT_EQ(out.result(), PostingResult::Posted) << "fund failed: " << words(out);
}

// A ledger over in-memory storage, with the reads and funding the tests share.
struct MemoryLedger
{
  std::shared_ptr<Catalog> catalog       = chart::standardCatalog();
  std::shared_ptr<MemoryStorage> storage = std::make_shared<MemoryStorage>();
  Ledger ledger{catalog, storage, options()};

  Reads reads() const noexcept
  {
    return Reads{ledger};
  }

  // Player `player`'s available money.
  Amount available(const std::uint64_t player, const MoneyConfig& moneyConfig = kEur) const noexcept
  {
    return reads().balance(availableAccount(player, moneyConfig));
  }

  Amount balance(const Account& account) const noexcept
  {
    return reads().balance(account);
  }

  std::optional<AccountData> account(const Account& account) const noexcept
  {
    return reads().account(account);
  }

  std::optional<JournalEntryData> journalEntry(const JournalEntryId& id) const noexcept
  {
    return reads().journalEntry(id);
  }

  std::optional<JournalEntryData> journalEntry(const PostingOutcome& outcome) const noexcept
  {
    return reads().journalEntry(outcome);
  }

  std::vector<JournalEntryData> journalEntriesByLink(const JournalEntryLink& link) const noexcept
  {
    return reads().journalEntriesByLink(link);
  }

  std::vector<AccountData>
  balancesOf(const OwnerType ownerType, const std::uint64_t owner, const std::optional<MoneyConfig>& moneyConfig = std::nullopt) const noexcept
  {
    return reads().balancesOf(ownerType, owner, moneyConfig);
  }

  std::optional<JournalEntryId> latestJournalEntryOf(const std::uint64_t owner, const AccountType type, const JournalTemplate templ) const noexcept
  {
    return reads().latestJournalEntryOf(owner, type, templ);
  }

  // Credits player `player`'s available money (any other account: test::fund).
  void fund(const std::uint64_t player, const Amount amount, const MoneyConfig& moneyConfig = kEur) noexcept
  {
    test::fund(ledger, availableAccount(player, moneyConfig), amount, "fund:" + std::to_string(player) + ":" + std::to_string(++fundSeq_));
  }

  ReconcileReport reconcile() noexcept
  {
    Reconciler r(*catalog, *storage);
    return r.run();
  }

private:
  std::uint64_t fundSeq_ = 0;
};

#ifdef LEDGER_WITH_POSTGRES
inline std::string env(const char* name, const char* fallback) noexcept
{
  const char* v = std::getenv(name);
  return std::string(v ? v : fallback);
}

// LEDGER_TEST_POSTGRES_PORT, 5432 when it is unset or not a port.
inline std::uint32_t postgresPort() noexcept
{
  const std::string text = env("LEDGER_TEST_POSTGRES_PORT", "5432");
  std::uint32_t port     = 0;
  const auto [end, ec]   = std::from_chars(text.data(), text.data() + text.size(), port);
  return ec == std::errc() && end == text.data() + text.size() && port > 0 && port <= 65535 ? port : 5432;
}

inline std::shared_ptr<sqlpp::postgresql::connection_config> postgresConfig(const std::string& database) noexcept
{
  auto c      = std::make_shared<sqlpp::postgresql::connection_config>();
  c->host     = env("LEDGER_TEST_POSTGRES_HOST", "127.0.0.1");
  c->port     = postgresPort();
  c->user     = env("LEDGER_TEST_POSTGRES_USER", "postgres");
  c->password = env("LEDGER_TEST_POSTGRES_PASSWORD", "");
  c->dbname   = database;
  return c;
}

inline bool postgresEnabled() noexcept
{
  const char* v = std::getenv("LEDGER_TEST_POSTGRES");
  return !v || std::string(v) != "0";
}

inline bool postgresRequired() noexcept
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
inline Connected connectTo(const std::string& database) noexcept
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
  explicit TestPool(std::shared_ptr<sqlpp::postgresql::connection_config> config) noexcept : config_(std::move(config))
  {
  }

  // Not noexcept: a new connection is sqlpp11's, which throws. The storage calls the source inside
  // its sqlpp11 boundary (PostgresStorage's ConnectionSource), which turns that into a failure.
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
    auto* const raw = c.release();
    const auto self = shared_from_this();
    return pg::Lease{
      .conn = raw,
      .hold = std::shared_ptr<void>(raw,
                                    [self](void* p) noexcept
                                    {
                                      self->release(static_cast<sqlpp::postgresql::connection*>(p));
                                    }),
    };
  }

  pg::ConnectionSource source() noexcept
  {
    const auto self = shared_from_this();
    return [self]()
    {
      return self->acquire(); // throws as acquire() does: see there
    };
  }

private:
  void release(sqlpp::postgresql::connection* c) noexcept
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
  PostgresTestDb(ConstructKey, std::unique_ptr<sqlpp::postgresql::connection> admin) noexcept
    : name_("ledger_test_" + std::to_string(::getpid()) + "_" + std::to_string(counter_++))
    , admin_(std::move(admin))
  {
  }

  // A statement that fails is kept in failure().
  static CreatedTestDb create() noexcept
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

  const StorageStatus& failure() const noexcept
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

  Connected connect() const noexcept
  {
    return connectTo(name_);
  }

  std::shared_ptr<pg::PostgresStorage> storage() const noexcept
  {
    const auto pool = std::make_shared<TestPool>(postgresConfig(name_));
    return std::make_shared<pg::PostgresStorage>(pool->source());
  }

  const std::string& name() const noexcept
  {
    return name_;
  }

private:
  void migrate() noexcept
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

  void keep(const StorageStatus& status) noexcept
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
