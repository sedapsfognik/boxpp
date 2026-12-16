// What each MySQL failure becomes, against a real server: sqlpp11's exceptions through guardedMysql
// (mysqlFailure, by the connection's mysql_errno).
//
// Skipped when BOXPP_TEST_MYSQL_HOST is not set (the variables:
// adapters/sql/mysql/MysqlSqlppIntegrationTest.cpp). The tests use the table boxpp_it_locks.

#include "adapters/sql/SqlppTestEnvironment.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <thread>

#include <boxpp/service/storage/StorageResult.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>
#include <boxpp/service/storage/mysql/GuardedMysql.hpp>
#include <gtest/gtest.h>
#include <sqlpp11/mysql/mysql.h>

#include <string_view>

namespace
{

constexpr std::string_view database = "mysql 'test'";

// A new connection to the test server; sqlpp11 throws when it can't connect, which fails the test.
std::unique_ptr<sqlpp::mysql::connection> connect()
{
  const std::optional<std::uint16_t> port = sqlpp_it::port("BOXPP_TEST_MYSQL_PORT", "3306");
  EXPECT_TRUE(port.has_value()) << "BOXPP_TEST_MYSQL_PORT is not a port number";
  const std::shared_ptr<sqlpp::mysql::connection_config> config = std::make_shared<sqlpp::mysql::connection_config>();
  config->host                                                  = sqlpp_it::env("BOXPP_TEST_MYSQL_HOST");
  config->port                                                  = port.value_or(3306);
  config->user                                                  = sqlpp_it::env("BOXPP_TEST_MYSQL_USER", "root");
  config->password                                              = sqlpp_it::env("BOXPP_TEST_MYSQL_PASSWORD");
  config->database                                              = sqlpp_it::env("BOXPP_TEST_MYSQL_DATABASE", "boxpp_test");
  config->charset                                               = "utf8mb4";
  config->auto_reconnect                                        = false; // as MysqlClient: a lost connection stays lost
  return std::make_unique<sqlpp::mysql::connection>(config);
}

// `statement` (one with no result set) on `connection` inside boxpp's catch of sqlpp11.
boxpp::StorageResult<void> run(sqlpp::mysql::connection& connection, const std::string& statement) noexcept
{
  return boxpp::guardedMysql<void>(database,
                                   connection,
                                   [&connection, &statement]
                                   {
                                     connection.execute(statement);
                                     return boxpp::StorageResult<void>::of();
                                   });
}

// The table two transactions fight over: rows 1 and 2.
void recreateLocks(sqlpp::mysql::connection& connection)
{
  connection.execute("DROP TABLE IF EXISTS boxpp_it_locks");
  connection.execute("CREATE TABLE boxpp_it_locks (id INT PRIMARY KEY, v INT NOT NULL) ENGINE = InnoDB");
  connection.execute("INSERT INTO boxpp_it_locks (id, v) VALUES (1, 0), (2, 0)");
}

class MysqlFailures : public ::testing::Test
{
protected:
  void SetUp() override
  {
    if (sqlpp_it::env("BOXPP_TEST_MYSQL_HOST").empty())
    {
      GTEST_SKIP() << "BOXPP_TEST_MYSQL_HOST is not set: no MySQL server to test against";
    }
  }
};

} // namespace

TEST_F(MysqlFailures, ADuplicateKeyIsDuplicate)
{
  const std::unique_ptr<sqlpp::mysql::connection> connection = connect();
  connection->execute("CREATE TEMPORARY TABLE boxpp_it_unique (id INT PRIMARY KEY) ENGINE = InnoDB");
  ASSERT_TRUE(run(*connection, "INSERT INTO boxpp_it_unique (id) VALUES (1)").ok());

  const boxpp::StorageResult<void> again = run(*connection, "INSERT INTO boxpp_it_unique (id) VALUES (1)");
  ASSERT_FALSE(again.ok());
  EXPECT_EQ(boxpp::failureOf(again).fault(), boxpp::StorageFault::Duplicate);
  EXPECT_EQ(boxpp::failureOf(again).message().rfind("mysql 'test'", 0), 0u) << boxpp::failureOf(again).message();
}

TEST_F(MysqlFailures, ARefusedStatementIsRejected)
{
  const std::unique_ptr<sqlpp::mysql::connection> connection = connect();
  const boxpp::StorageResult<void> refused                   = run(*connection, "DELETE FROM boxpp_it_no_such_table");
  ASSERT_FALSE(refused.ok());
  EXPECT_EQ(boxpp::failureOf(refused).fault(), boxpp::StorageFault::Rejected);
}

TEST_F(MysqlFailures, ALockWaitTimeoutIsFailedAndBusy)
{
  const std::unique_ptr<sqlpp::mysql::connection> holder = connect();
  const std::unique_ptr<sqlpp::mysql::connection> waiter = connect();
  recreateLocks(*holder);
  holder->execute("START TRANSACTION");
  holder->execute("UPDATE boxpp_it_locks SET v = 1 WHERE id = 1");
  waiter->execute("SET SESSION innodb_lock_wait_timeout = 1");
  waiter->execute("START TRANSACTION");

  const boxpp::StorageResult<void> waited = run(*waiter, "UPDATE boxpp_it_locks SET v = 2 WHERE id = 1");
  ASSERT_FALSE(waited.ok());
  EXPECT_EQ(boxpp::failureOf(waited).fault(), boxpp::StorageFault::Failed);
  EXPECT_NE(boxpp::failureOf(waited).message().find("busy"), std::string::npos) << boxpp::failureOf(waited).message();
  waiter->execute("ROLLBACK");
  holder->execute("ROLLBACK");
}

TEST_F(MysqlFailures, ADeadlockIsRetryable)
{
  const std::unique_ptr<sqlpp::mysql::connection> first  = connect();
  const std::unique_ptr<sqlpp::mysql::connection> second = connect();
  recreateLocks(*first);
  first->execute("START TRANSACTION");
  first->execute("UPDATE boxpp_it_locks SET v = 1 WHERE id = 1");
  second->execute("START TRANSACTION");
  second->execute("UPDATE boxpp_it_locks SET v = 2 WHERE id = 2");

  // Each now waits for the row the other holds: InnoDB ends one of them at once.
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
  EXPECT_EQ(boxpp::failureOf(victim).fault(), boxpp::StorageFault::Retryable) << boxpp::failureOf(victim).message();
  first->execute("ROLLBACK");
  second->execute("ROLLBACK");
}

TEST_F(MysqlFailures, AKilledConnectionIsFailed)
{
  const std::unique_ptr<sqlpp::mysql::connection> doomed = connect();
  const std::unique_ptr<sqlpp::mysql::connection> killer = connect();
  const std::uint64_t id                                 = mysql_thread_id(doomed->native_handle()); // unsigned long: the C API's
  killer->execute("KILL " + std::to_string(id));

  const boxpp::StorageResult<void> lost = run(*doomed, "DO 1");
  ASSERT_FALSE(lost.ok());
  EXPECT_EQ(boxpp::failureOf(lost).fault(), boxpp::StorageFault::Failed) << boxpp::failureOf(lost).message();
}
