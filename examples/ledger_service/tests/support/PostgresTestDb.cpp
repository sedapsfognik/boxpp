#include "support/PostgresTestDb.hpp"

#include "generated/cpp/types/DbLockTimeout.hpp"
#include "ledger/core/ExpectValid.hpp"
#include "ledger/storage/RawSql.hpp"
#include "support/ConnectTo.hpp"
#include "support/PostgresSettings.hpp"
#include "support/TestPool.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <unistd.h>
#include <utility>
#include <vector>

#include <boxpp/service/storage/StorageResult.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>

#include <system_error>

namespace ledger::test
{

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
  TestConnection admin = connectTo(environmentOr("LEDGER_TEST_POSTGRES_ADMIN_DATABASE", "postgres"));
  if (!admin.connection)
  {
    return CreatedTestDb{
      .db          = nullptr,
      .unavailable = admin.error,
    };
  }

  auto db = std::make_unique<PostgresTestDb>(ConstructKey{}, std::move(admin.connection));
  db->migrate();
  return CreatedTestDb{
    .db          = std::move(db),
    .unavailable = {},
  };
}

const std::optional<boxpp::StorageError>& PostgresTestDb::failure() const noexcept
{
  return failure_;
}

TestConnection PostgresTestDb::connect() const noexcept
{
  return connectTo(name_);
}

std::shared_ptr<pg::PostgresStorage> PostgresTestDb::storage() const noexcept
{
  const auto pool = std::make_shared<TestPool>(postgresConfig(name_));
  // The lock timeout the service runs with (config/settings.example.json).
  const ledger_api::DbLockTimeout dbLockTimeout = expectValid(ledger_api::DbLockTimeout::create(std::chrono::milliseconds(500)), "a lock timeout of 500 ms");
  return std::make_shared<pg::PostgresStorage>(pool->source(), dbLockTimeout);
}

const std::string& PostgresTestDb::name() const noexcept
{
  return name_;
}

void PostgresTestDb::migrate() noexcept
{
  keepFirstFailure(pg::execute(*admin_, "DROP DATABASE IF EXISTS " + name_ + " WITH (FORCE)"));
  keepFirstFailure(pg::execute(*admin_, "CREATE DATABASE " + name_));
  const TestConnection connected = connect();
  if (!connected.connection)
  {
    keepFirstFailure(boxpp::StorageResult<void>::ofError(boxpp::StorageErrorType::Unavailable, "can't connect to " + name_ + ": " + connected.error));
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
    keepFirstFailure(
      boxpp::StorageResult<void>::ofError(boxpp::StorageErrorType::Unavailable, std::string("can't list ") + LEDGER_MIGRATIONS_DIR + ": " + error.message()));
    return;
  }

  std::sort(files.begin(), files.end());
  for (const std::string& file : files)
  {
    keepFirstFailure(pg::applyMigrationFile(*connected.connection, file));
  }
}

void PostgresTestDb::keepFirstFailure(const boxpp::StorageResult<void>& status) noexcept
{
  if (!status.ok() && !failure_)
  {
    failure_ = errorOf(status);
  }
}

} // namespace ledger::test
