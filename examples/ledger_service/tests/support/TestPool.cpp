#include "support/TestPool.hpp"

#include <utility>

#include <boxpp/CheckedAccess.hpp>

namespace ledger::test
{

TestPool::TestPool(std::shared_ptr<sqlpp::postgresql::connection_config> config) noexcept : config_(std::move(config))
{
}

pg::Lease TestPool::acquire()
{
  std::unique_ptr<sqlpp::postgresql::connection> connection;
  {
    std::lock_guard lock(mutex_);
    if (std::unique_ptr<sqlpp::postgresql::connection>* const last = boxpp::lastOf(idle_))
    {
      connection = std::move(*last);
      idle_.pop_back();
    }
  }

  if (!connection)
  {
    connection = std::make_unique<sqlpp::postgresql::connection>(config_);
  }

  sqlpp::postgresql::connection* const raw = connection.release();
  const std::shared_ptr<TestPool> self     = shared_from_this();
  return pg::Lease{
    .connection = raw,
    .poolGuard  = std::shared_ptr<void>(raw,
                                       [self](void* held) noexcept
                                       {
                                         self->release(static_cast<sqlpp::postgresql::connection*>(held));
                                       }),
  };
}

pg::PostgresStorage::ConnectionSource TestPool::source() noexcept
{
  const std::shared_ptr<TestPool> self = shared_from_this();
  return [self]()
  {
    return self->acquire(); // throws as acquire() does: see there
  };
}

void TestPool::release(sqlpp::postgresql::connection* connection) noexcept
{
  std::lock_guard lock(mutex_);
  idle_.emplace_back(connection);
}

} // namespace ledger::test
