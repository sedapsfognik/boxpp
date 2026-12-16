#pragma once

#include "ledger/storage/PostgresStorage.hpp"

#include <memory>
#include <mutex>
#include <optional>
#include <vector>

#include <boxpp/service/storage/postgres/PostgresConnectionGuard.hpp>
#include <sqlpp11/postgresql/connection.h>
#include <sqlpp11/postgresql/connection_config.h>

namespace ledger::test
{

// Connections to one database, lent as boxpp's connection guards (what boxpp's pool is in the
// service). Grows on demand: the concurrency tests use one connection per thread.
class TestPool : public std::enable_shared_from_this<TestPool>
{
public:
  explicit TestPool(std::shared_ptr<sqlpp::postgresql::connection_config> config) noexcept;

  // Not noexcept: a new connection is sqlpp11's, which throws. The storage lends inside its sqlpp11
  // boundary (boxpp::lentConnection), which turns that into a failure.
  std::optional<boxpp::PostgresConnectionGuard> acquire();

  // acquire(), as the storage's lender.
  boxpp::PostgresConnectionGuard::Lender source() noexcept;

private:
  void release(std::shared_ptr<sqlpp::postgresql::connection> connection) noexcept;

  std::shared_ptr<sqlpp::postgresql::connection_config> config_;
  std::mutex mutex_;
  std::vector<std::shared_ptr<sqlpp::postgresql::connection>> idle_;
};

} // namespace ledger::test
