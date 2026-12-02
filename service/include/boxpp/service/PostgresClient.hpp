#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include <settings/DbSettings.hpp>
#include <sqlpp11/postgresql/postgresql.h>
#include <sqlpp11/sqlpp11.h>

#include <condition_variable>

namespace boxpp
{

/// A pooled PostgreSQL connection, returned to the pool when the guard is destroyed.
class PostgresConnectionGuard
{
public:
  PostgresConnectionGuard(std::shared_ptr<sqlpp::postgresql::connection> conn,
                          std::function<void(std::shared_ptr<sqlpp::postgresql::connection>)> release_func)
    : connection_(std::move(conn)), release_func_(std::move(release_func))
  {
  }

  ~PostgresConnectionGuard()
  {
    if (connection_ && release_func_)
    {
      release_func_(connection_);
    }
  }

  PostgresConnectionGuard(const PostgresConnectionGuard&)            = delete;
  PostgresConnectionGuard& operator=(const PostgresConnectionGuard&) = delete;

  PostgresConnectionGuard(PostgresConnectionGuard&& other) noexcept
    : connection_(std::move(other.connection_)), release_func_(std::move(other.release_func_))
  {
    other.connection_   = nullptr;
    other.release_func_ = nullptr;
  }

  sqlpp::postgresql::connection& operator*()
  {
    return *connection_;
  }
  sqlpp::postgresql::connection* operator->()
  {
    return connection_.get();
  }

private:
  std::shared_ptr<sqlpp::postgresql::connection> connection_;
  std::function<void(std::shared_ptr<sqlpp::postgresql::connection>)> release_func_;
};

/**
 * @brief PostgreSQL client wrapper using sqlpp11
 *
 * Manages a PostgreSQL connection pool using the sqlpp11 PostgreSQL connector.
 * Same shape as MysqlClient: connect() opens `pool_size` connections,
 * acquireConnection() lends one out (blocking while all are in use).
 * Configured by the `postgres` section of the service settings (DbSettings).
 */
class PostgresClient
{
public:
  explicit PostgresClient(DbSettings::CPtr settings);
  ~PostgresClient();

  PostgresClient(const PostgresClient&)            = delete;
  PostgresClient& operator=(const PostgresClient&) = delete;

  bool connect();

  void disconnect();

  bool isConnected() const;

  PostgresConnectionGuard acquireConnection();

  bool execute(const std::string& query);

private:
  void releaseConnection(std::shared_ptr<sqlpp::postgresql::connection> conn);
  std::shared_ptr<sqlpp::postgresql::connection> createConnection();

  std::string host_;
  std::string user_;
  std::string password_;
  std::string database_;
  uint16_t port_;
  bool debugOn_;
  size_t poolSize_;

  std::vector<std::shared_ptr<sqlpp::postgresql::connection>> pool_;
  std::vector<std::shared_ptr<sqlpp::postgresql::connection>> availableConnections_;
  mutable std::mutex poolMutex_;
  std::condition_variable poolCondition_;
  bool connected_ = false;
};

} // namespace boxpp
