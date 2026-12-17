// What each PostgreSQL failure becomes, against a real server: sqlpp11's exceptions through
// guardedPostgres (postgresError), and the SQLSTATE mapping the outbox store reads (postgresErrorType).
//
// The live tests are skipped when BOXPP_TEST_POSTGRES_HOST is not set (the variables:
// adapters/sql/postgres/PostgresSqlppIntegrationTest.cpp). They use the table boxpp_it_locks.

#include "adapters/sql/SqlppTestEnvironment.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <thread>

#include <boxpp/service/storage/StorageResult.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <boxpp/service/storage/postgres/GuardedPostgres.hpp>
#include <boxpp/service/storage/postgres/PostgresErrors.hpp>
#include <gtest/gtest.h>
#include <sqlpp11/postgresql/postgresql.h>

#include <string_view>

namespace
{

constexpr std::string_view database = "postgres 'test'";

// A new connection to the test server; sqlpp11 throws when it can't connect, which fails the test.
std::unique_ptr<sqlpp::postgresql::connection> connect()
{
  const std::optional<std::uint16_t> port = sqlpp_it::port("BOXPP_TEST_POSTGRES_PORT", "5432");
  EXPECT_TRUE(port.has_value()) << "BOXPP_TEST_POSTGRES_PORT is not a port number";
  const std::shared_ptr<sqlpp::postgresql::connection_config> config = std::make_shared<sqlpp::postgresql::connection_config>();
  config->host                                                       = sqlpp_it::env("BOXPP_TEST_POSTGRES_HOST");
  config->port                                                       = port.value_or(5432);
  config->user                                                       = sqlpp_it::env("BOXPP_TEST_POSTGRES_USER", "postgres");
  config->password                                                   = sqlpp_it::env("BOXPP_TEST_POSTGRES_PASSWORD");
  config->dbname                                                     = sqlpp_it::env("BOXPP_TEST_POSTGRES_DATABASE", "boxpp_test");
  return std::make_unique<sqlpp::postgresql::connection>(config);
}

// `statement` on `connection` inside boxpp's one catch of sqlpp11.
boxpp::StorageResult<void> run(sqlpp::postgresql::connection& connection, const std::string& statement) noexcept
{
  return boxpp::guardedPostgres<void>(database,
                                      [&connection, &statement]
                                      {
                                        connection.execute(statement);
                                        return boxpp::StorageResult<void>::of();
                                      });
}

// The table two transactions fight over: rows 1 and 2.
void recreateLocks(sqlpp::postgresql::connection& connection)
{
  connection.execute("DROP TABLE IF EXISTS boxpp_it_locks");
  connection.execute("CREATE TABLE boxpp_it_locks (id INT PRIMARY KEY, v INT NOT NULL)");
  connection.execute("INSERT INTO boxpp_it_locks (id, v) VALUES (1, 0), (2, 0)");
}

class PostgresErrors : public ::testing::Test
{
protected:
  void SetUp() override
  {
    if (sqlpp_it::env("BOXPP_TEST_POSTGRES_HOST").empty())
    {
      GTEST_SKIP() << "BOXPP_TEST_POSTGRES_HOST is not set: no PostgreSQL server to test against";
    }
  }
};

} // namespace

TEST(PostgresErrorType, EachSqlStateHasItsFault)
{
  EXPECT_EQ(boxpp::postgresErrorType("23505"), boxpp::StorageErrorType::Duplicate);
  EXPECT_EQ(boxpp::postgresErrorType("40P01"), boxpp::StorageErrorType::Retryable);
  EXPECT_EQ(boxpp::postgresErrorType("40001"), boxpp::StorageErrorType::Retryable);
  EXPECT_EQ(boxpp::postgresErrorType("55P03"), boxpp::StorageErrorType::Unavailable);
  EXPECT_EQ(boxpp::postgresErrorType("08006"), boxpp::StorageErrorType::Unavailable);
  EXPECT_EQ(boxpp::postgresErrorType("57P01"), boxpp::StorageErrorType::Unavailable);
  EXPECT_EQ(boxpp::postgresErrorType("42P01"), boxpp::StorageErrorType::Rejected);
  EXPECT_EQ(boxpp::postgresErrorType("23502"), boxpp::StorageErrorType::Rejected);
  EXPECT_EQ(boxpp::postgresErrorType(""), boxpp::StorageErrorType::Rejected);
}

TEST_F(PostgresErrors, AUniqueViolationIsDuplicate)
{
  const std::unique_ptr<sqlpp::postgresql::connection> connection = connect();
  connection->execute("CREATE TEMPORARY TABLE boxpp_it_unique (id INT PRIMARY KEY)");
  ASSERT_TRUE(run(*connection, "INSERT INTO boxpp_it_unique (id) VALUES (1)").ok());

  const boxpp::StorageResult<void> again = run(*connection, "INSERT INTO boxpp_it_unique (id) VALUES (1)");
  ASSERT_FALSE(again.ok());
  EXPECT_EQ(boxpp::errorOf(again).type(), boxpp::StorageErrorType::Duplicate);
  EXPECT_EQ(boxpp::errorOf(again).message().rfind("postgres 'test'", 0), 0u) << boxpp::errorOf(again).message();
}

TEST_F(PostgresErrors, ARefusedStatementIsRejected)
{
  const std::unique_ptr<sqlpp::postgresql::connection> connection = connect();
  const boxpp::StorageResult<void> refused                        = run(*connection, "SELECT * FROM boxpp_it_no_such_table");
  ASSERT_FALSE(refused.ok());
  EXPECT_EQ(boxpp::errorOf(refused).type(), boxpp::StorageErrorType::Rejected);
}

TEST_F(PostgresErrors, ALockTimeoutIsFailedAndBusy)
{
  const std::unique_ptr<sqlpp::postgresql::connection> holder = connect();
  const std::unique_ptr<sqlpp::postgresql::connection> waiter = connect();
  recreateLocks(*holder);
  holder->execute("BEGIN");
  holder->execute("UPDATE boxpp_it_locks SET v = 1 WHERE id = 1");
  waiter->execute("BEGIN");
  waiter->execute("SET LOCAL lock_timeout = '100ms'");

  const boxpp::StorageResult<void> waited = run(*waiter, "UPDATE boxpp_it_locks SET v = 2 WHERE id = 1");
  ASSERT_FALSE(waited.ok());
  EXPECT_EQ(boxpp::errorOf(waited).type(), boxpp::StorageErrorType::Unavailable);
  EXPECT_NE(boxpp::errorOf(waited).message().find("busy"), std::string::npos) << boxpp::errorOf(waited).message();
  waiter->execute("ROLLBACK");
  holder->execute("ROLLBACK");
}

TEST_F(PostgresErrors, ADeadlockIsRetryable)
{
  const std::unique_ptr<sqlpp::postgresql::connection> first  = connect();
  const std::unique_ptr<sqlpp::postgresql::connection> second = connect();
  recreateLocks(*first);
  first->execute("BEGIN");
  first->execute("UPDATE boxpp_it_locks SET v = 1 WHERE id = 1");
  second->execute("BEGIN");
  second->execute("UPDATE boxpp_it_locks SET v = 2 WHERE id = 2");

  // Each now waits for the row the other holds: PostgreSQL ends one of them (deadlock_timeout, 1 s).
  std::optional<boxpp::StorageResult<void>> firstWaited;
  std::thread crossing(
    [&firstWaited, &first]
    {
      firstWaited.emplace(run(*first, "UPDATE boxpp_it_locks SET v = 1 WHERE id = 2"));
    });

  const boxpp::StorageResult<void> secondWaited = run(*second, "UPDATE boxpp_it_locks SET v = 2 WHERE id = 1");
  crossing.join();

  ASSERT_TRUE(firstWaited.has_value());
  ASSERT_NE(firstWaited->ok(), secondWaited.ok()) << "exactly one transaction is the deadlock's victim";
  const boxpp::StorageResult<void>& victim = firstWaited->ok() ? secondWaited : *firstWaited;
  EXPECT_EQ(boxpp::errorOf(victim).type(), boxpp::StorageErrorType::Retryable) << boxpp::errorOf(victim).message();
  first->execute("ROLLBACK");
  second->execute("ROLLBACK");
}

TEST_F(PostgresErrors, ATerminatedConnectionIsFailed)
{
  const std::unique_ptr<sqlpp::postgresql::connection> doomed = connect();
  const std::unique_ptr<sqlpp::postgresql::connection> killer = connect();
  const std::int32_t pid                                      = PQbackendPID(doomed->native_handle()); // int: libpq's
  killer->execute("SELECT pg_terminate_backend(" + std::to_string(pid) + ", 5000)");

  const boxpp::StorageResult<void> lost = run(*doomed, "SELECT 1");
  ASSERT_FALSE(lost.ok());
  EXPECT_EQ(boxpp::errorOf(lost).type(), boxpp::StorageErrorType::Unavailable) << boxpp::errorOf(lost).message();
}
