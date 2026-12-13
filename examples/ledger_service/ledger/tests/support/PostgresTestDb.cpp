#include "support/PostgresTestDb.hpp"

#include "ledger/core/StorageFailures.hpp"
#include "ledger/storage/RawSql.hpp"
#include "support/ConnectTo.hpp"
#include "support/PostgresSettings.hpp"
#include "support/TestPool.hpp"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <unistd.h>
#include <utility>
#include <vector>

#include <system_error>

namespace ledger::test
{

PostgresTestDb::ConstructKey::ConstructKey() noexcept = default;

PostgresTestDb::PostgresTestDb(ConstructKey, std::unique_ptr<sqlpp::postgresql::connection> admin) noexcept
  : name_("ledger_test_" + std::to_string(::getpid()) + "_" + std::to_string(counter_++))
  , admin_(std::move(admin))
{
}

PostgresTestDb::~PostgresTestDb() noexcept
{
  if (std::getenv("LEDGER_TEST_KEEP_DB") == nullptr)
  {
    pg::execute(*admin_, "DROP DATABASE IF EXISTS " + name_ + " WITH (FORCE)");
  }
}

CreatedTestDb PostgresTestDb::create() noexcept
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

const StorageStatus& PostgresTestDb::failure() const noexcept
{
  return failure_;
}

Connected PostgresTestDb::connect() const noexcept
{
  return connectTo(name_);
}

std::shared_ptr<pg::PostgresStorage> PostgresTestDb::storage() const noexcept
{
  const auto pool = std::make_shared<TestPool>(postgresConfig(name_));
  return std::make_shared<pg::PostgresStorage>(pool->source());
}

const std::string& PostgresTestDb::name() const noexcept
{
  return name_;
}

void PostgresTestDb::migrate() noexcept
{
  keep(pg::execute(*admin_, "DROP DATABASE IF EXISTS " + name_ + " WITH (FORCE)"));
  keep(pg::execute(*admin_, "CREATE DATABASE " + name_));
  const auto connected = connect();
  if (!connected.conn)
  {
    keep(storageFailure(StorageFault::Failed, "can't connect to " + name_ + ": " + connected.error));
    return;
  }
  std::vector<std::string> files;
  std::error_code error;
  for (std::filesystem::directory_iterator it(LEDGER_MIGRATIONS_DIR, error), end; !error && it != end; it.increment(error))
  {
    files.push_back(it->path().string());
  }
  if (error)
  {
    keep(storageFailure(StorageFault::Failed, std::string("can't list ") + LEDGER_MIGRATIONS_DIR + ": " + error.message()));
    return;
  }
  std::sort(files.begin(), files.end());
  for (const auto& file : files)
  {
    keep(pg::applyMigrationFile(*connected.conn, file));
  }
}

void PostgresTestDb::keep(const StorageStatus& status) noexcept
{
  if (status && !failure_)
  {
    failure_ = status;
  }
}

} // namespace ledger::test
