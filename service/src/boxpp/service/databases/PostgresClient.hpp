#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/service/storage/postgres/PostgresConnectionGuard.hpp>
#include <settings/DbSettings.hpp>
#include <sqlpp11/postgresql/postgresql.h>
#include <sqlpp11/sqlpp11.h>

#include <condition_variable>

namespace boxpp
{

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
  explicit PostgresClient(DbSettings::CPtr settings) noexcept;
  ~PostgresClient() noexcept;

  PostgresClient(const PostgresClient&)            = delete;
  PostgresClient& operator=(const PostgresClient&) = delete;

  bool connect() noexcept;

  void disconnect() noexcept;

  bool isConnected() const noexcept;

  /// A pooled connection, blocking while all are lent out; empty when the pool isn't connected.
  std::optional<PostgresConnectionGuard> acquireConnection() noexcept;

  bool execute(const std::string& query) noexcept;

private:
  void releaseConnection(std::shared_ptr<sqlpp::postgresql::connection> connection) noexcept;
  // A new connection, or nullptr with `error` set (sqlpp11 throws when it can't connect).
  std::shared_ptr<sqlpp::postgresql::connection> createConnection(std::string& error) noexcept;

  std::string host_;
  std::string user_;
  std::string password_;
  std::string database_;
  std::uint16_t port_;
  bool debugOn_;
  std::uint64_t poolSize_;

  std::vector<std::shared_ptr<sqlpp::postgresql::connection>> pool_;
  std::vector<std::shared_ptr<sqlpp::postgresql::connection>> availableConnections_;
  mutable std::mutex poolMutex_;
  std::condition_variable poolCondition_;
  bool connected_ = false;
};

} // namespace boxpp
