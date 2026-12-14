#pragma once

#include <functional>
#include <memory>

#include <sqlpp11/postgresql/postgresql.h>

namespace boxpp
{

/// A PostgreSQL connection lent out by PostgresClient::acquireConnection(), returned to the pool when the
/// guard is destroyed. Let it go out of scope: a guard that is kept exhausts the pool.
class PostgresConnectionGuard
{
public:
  using Release = std::function<void(std::shared_ptr<sqlpp::postgresql::connection>)>;

  PostgresConnectionGuard(std::shared_ptr<sqlpp::postgresql::connection> connection, Release release) noexcept;

  ~PostgresConnectionGuard() noexcept;

  PostgresConnectionGuard(const PostgresConnectionGuard&)            = delete;
  PostgresConnectionGuard& operator=(const PostgresConnectionGuard&) = delete;

  PostgresConnectionGuard(PostgresConnectionGuard&& other) noexcept;

  sqlpp::postgresql::connection& operator*() noexcept;

  sqlpp::postgresql::connection* operator->() noexcept;

private:
  std::shared_ptr<sqlpp::postgresql::connection> connection_;
  Release release_;
};

} // namespace boxpp
