#pragma once

#include <functional>
#include <memory>
#include <optional>

#include <sqlpp11/postgresql/postgresql.h>

namespace boxpp
{

/// A PostgreSQL connection lent out by a pool (PostgresClient::acquireConnection(), a test's own pool),
/// returned to it when the guard is destroyed. Let it go out of scope: a guard that is kept exhausts the
/// pool.
class PostgresConnectionGuard
{
public:
  /// Gives the connection back to its pool.
  using Release = std::function<void(std::shared_ptr<sqlpp::postgresql::connection>)>;
  /// Lends a connection, std::nullopt when its pool has none (not connected): what a storage borrows its
  /// connections from (lentConnection(), LentConnection.hpp).
  using Lender = std::function<std::optional<PostgresConnectionGuard>()>;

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
