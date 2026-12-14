#pragma once

#include "ledger/storage/Lease.hpp"
#include "ledger/storage/PostgresStorage.hpp"

#include <memory>
#include <mutex>
#include <vector>

#include <sqlpp11/postgresql/connection.h>
#include <sqlpp11/postgresql/connection_config.h>

namespace ledger::test
{

// Connections to one database, handed out as the storage's leases (what boxpp's pool is in the
// service). Grows on demand: the concurrency tests use one connection per thread.
class TestPool : public std::enable_shared_from_this<TestPool>
{
public:
  explicit TestPool(std::shared_ptr<sqlpp::postgresql::connection_config> config) noexcept;

  // Not noexcept: a new connection is sqlpp11's, which throws. The storage calls the source inside
  // its sqlpp11 boundary (PostgresStorage's ConnectionSource), which turns that into a failure.
  pg::Lease acquire();

  // acquire(), as the storage's connection source.
  pg::PostgresStorage::ConnectionSource source() noexcept;

private:
  void release(sqlpp::postgresql::connection* connection) noexcept;

  std::shared_ptr<sqlpp::postgresql::connection_config> config_;
  std::mutex mutex_;
  std::vector<std::unique_ptr<sqlpp::postgresql::connection>> idle_;
};

} // namespace ledger::test
