#pragma once

#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include <settings/DbSettings.hpp>
#include <sqlpp11/mysql/mysql.h>
#include <sqlpp11/sqlpp11.h>

#include <condition_variable>

namespace boxpp
{

class MysqlConnectionGuard
{
public:
  MysqlConnectionGuard(std::shared_ptr<sqlpp::mysql::connection> conn, std::function<void(std::shared_ptr<sqlpp::mysql::connection>)> releaseFunc) noexcept
    : connection_(conn)
    , releaseFunc_(releaseFunc)
  {
  }

  ~MysqlConnectionGuard() noexcept
  {
    if (connection_ && releaseFunc_)
    {
      releaseFunc_(connection_);
    }
  }

  MysqlConnectionGuard(const MysqlConnectionGuard&)            = delete;
  MysqlConnectionGuard& operator=(const MysqlConnectionGuard&) = delete;

  MysqlConnectionGuard(MysqlConnectionGuard&& other) noexcept : connection_(std::move(other.connection_)), releaseFunc_(std::move(other.releaseFunc_))
  {
    other.connection_  = nullptr;
    other.releaseFunc_ = nullptr;
  }

  sqlpp::mysql::connection& operator*()
  {
    return *connection_;
  }

  sqlpp::mysql::connection* operator->()
  {
    return connection_.get();
  }

private:
  std::shared_ptr<sqlpp::mysql::connection> connection_;
  std::function<void(std::shared_ptr<sqlpp::mysql::connection>)> releaseFunc_;
};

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
  void releaseConnection(std::shared_ptr<sqlpp::mysql::connection> conn) noexcept;
  // A new connection, or nullptr with `error` set (sqlpp11 throws when it can't connect).
  std::shared_ptr<sqlpp::mysql::connection> createConnection(std::string& error) noexcept;

  std::string host_;
  std::string user_;
  std::string password_;
  std::string database_;
  uint16_t port_;
  bool debugOn_;
  std::uint64_t poolSize_;

  std::vector<std::shared_ptr<sqlpp::mysql::connection>> pool_;
  std::vector<std::shared_ptr<sqlpp::mysql::connection>> availableConnections_;
  mutable std::mutex poolMutex_;
  std::condition_variable poolCondition_;
  bool connected_ = false;
};

} // namespace boxpp
