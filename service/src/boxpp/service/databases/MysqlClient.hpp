#pragma once

#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/service/databases/MysqlConnectionGuard.hpp>
#include <settings/DbSettings.hpp>
#include <sqlpp11/mysql/mysql.h>
#include <sqlpp11/sqlpp11.h>

#include <condition_variable>

namespace boxpp
{

/**
 * @brief MySQL client wrapper using sqlpp11
 *
 * Manages MySQL connection pool using the sqlpp11 library.
 * Provides thread-safe access to database operations.
 */
class MysqlClient
{
public:
  explicit MysqlClient(DbSettings::CPtr settings) noexcept;
  ~MysqlClient() noexcept;

  MysqlClient(const MysqlClient&)            = delete;
  MysqlClient& operator=(const MysqlClient&) = delete;

  bool connect() noexcept;

  void disconnect() noexcept;

  bool isConnected() const noexcept;

  /// A pooled connection, blocking while all are lent out; empty when the pool isn't connected.
  std::optional<MysqlConnectionGuard> acquireConnection() noexcept;

  bool execute(const std::string& query) noexcept;

private:
  void releaseConnection(std::shared_ptr<sqlpp::mysql::connection> connection) noexcept;
  // A new connection, or nullptr with `error` set (sqlpp11 throws when it can't connect).
  std::shared_ptr<sqlpp::mysql::connection> createConnection(std::string& error) noexcept;

  std::string host_;
  std::string user_;
  std::string password_;
  std::string database_;
  std::uint16_t port_;
  bool debugOn_;
  std::uint64_t poolSize_;

  std::vector<std::shared_ptr<sqlpp::mysql::connection>> pool_;
  std::vector<std::shared_ptr<sqlpp::mysql::connection>> availableConnections_;
  mutable std::mutex poolMutex_;
  std::condition_variable poolCondition_;
  bool connected_ = false;
};

} // namespace boxpp
