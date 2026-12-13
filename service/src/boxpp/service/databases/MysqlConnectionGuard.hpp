#pragma once

#include <functional>
#include <memory>

#include <sqlpp11/mysql/mysql.h>

namespace boxpp
{

/// A MySQL connection lent out by MysqlClient::acquireConnection(), returned to the pool when the
/// guard is destroyed. Let it go out of scope: a guard that is kept exhausts the pool.
class MysqlConnectionGuard
{
public:
  using Release = std::function<void(std::shared_ptr<sqlpp::mysql::connection>)>;

  MysqlConnectionGuard(std::shared_ptr<sqlpp::mysql::connection> connection, Release release) noexcept;

  ~MysqlConnectionGuard() noexcept;

  MysqlConnectionGuard(const MysqlConnectionGuard&)            = delete;
  MysqlConnectionGuard& operator=(const MysqlConnectionGuard&) = delete;

  MysqlConnectionGuard(MysqlConnectionGuard&& other) noexcept;

  sqlpp::mysql::connection& operator*() noexcept;

  sqlpp::mysql::connection* operator->() noexcept;

private:
  std::shared_ptr<sqlpp::mysql::connection> connection_;
  Release release_;
};

} // namespace boxpp
