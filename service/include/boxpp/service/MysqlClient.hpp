#pragma once

#include <cstdint>
#include <memory>
#include <mutex>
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
  MysqlConnectionGuard(std::shared_ptr<sqlpp::mysql::connection> conn, std::function<void(std::shared_ptr<sqlpp::mysql::connection>)> release_func)
    : connection_(conn)
    , release_func_(release_func)
  {
  }

  ~MysqlConnectionGuard()
  {
    if (connection_ && release_func_)
    {
      release_func_(connection_);
    }
  }

  MysqlConnectionGuard(const MysqlConnectionGuard&)            = delete;
  MysqlConnectionGuard& operator=(const MysqlConnectionGuard&) = delete;

  MysqlConnectionGuard(MysqlConnectionGuard&& other) noexcept : connection_(std::move(other.connection_)), release_func_(std::move(other.release_func_))
  {
    other.connection_   = nullptr;
    other.release_func_ = nullptr;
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
  std::function<void(std::shared_ptr<sqlpp::mysql::connection>)> release_func_;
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
  explicit MysqlClient(DbSettings::CPtr settings);
  ~MysqlClient();

  MysqlClient(const MysqlClient&)            = delete;
  MysqlClient& operator=(const MysqlClient&) = delete;

  bool connect();

  void disconnect();

  bool isConnected() const;

  MysqlConnectionGuard acquireConnection();

  bool execute(const std::string& query);

private:
  void releaseConnection(std::shared_ptr<sqlpp::mysql::connection> conn);
  std::shared_ptr<sqlpp::mysql::connection> createConnection();

  std::string host_;
  std::string user_;
  std::string password_;
  std::string database_;
  uint16_t port_;
  bool debugOn_;
  std::uint64_t poolSize_;

  std::vector<std::shared_ptr<sqlpp::mysql::connection>> pool_;
  std::vector<std::shared_ptr<sqlpp::mysql::connection>> availableConnections_;
  std::mutex poolMutex_;
  std::condition_variable poolCondition_;
  bool connected_ = false;
};

} // namespace boxpp
