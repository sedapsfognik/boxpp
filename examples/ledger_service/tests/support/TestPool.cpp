#include "support/TestPool.hpp"

#include <utility>

#include <boxpp/CheckedAccess.hpp>

namespace ledger::test
{

TestPool::TestPool(std::shared_ptr<sqlpp::postgresql::connection_config> config) noexcept : config_(std::move(config))
{
}

std::optional<boxpp::PostgresConnectionGuard> TestPool::acquire()
{
  std::shared_ptr<sqlpp::postgresql::connection> connection;
  {
    std::lock_guard lock(mutex_);
    if (std::shared_ptr<sqlpp::postgresql::connection>* const last = boxpp::lastOf(idle_))
    {
      connection = std::move(*last);
      idle_.pop_back();
    }
  }

  if (!connection)
  {
    connection = std::make_shared<sqlpp::postgresql::connection>(config_);
  }

  const std::shared_ptr<TestPool> self = shared_from_this();
  return boxpp::PostgresConnectionGuard(std::move(connection),
                                        [self](std::shared_ptr<sqlpp::postgresql::connection> held) noexcept
                                        {
                                          self->release(std::move(held));
                                        });
}

boxpp::PostgresConnectionGuard::Lender TestPool::source() noexcept
{
  const std::shared_ptr<TestPool> self = shared_from_this();
  return [self]()
  {
    return self->acquire(); // throws as acquire() does: see there
  };
}

void TestPool::release(std::shared_ptr<sqlpp::postgresql::connection> connection) noexcept
{
  std::lock_guard lock(mutex_);
  idle_.push_back(std::move(connection));
}

} // namespace ledger::test
