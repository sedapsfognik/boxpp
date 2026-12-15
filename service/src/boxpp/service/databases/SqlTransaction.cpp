#include <exception>
#include <utility>

#include <boxpp/service/Failures.hpp>
#include <boxpp/service/databases/SqlTransaction.hpp>
#include <sqlpp11/postgresql/exception.h>

namespace boxpp
{

SqlTransaction::SqlTransaction(PostgresConnectionGuard guard, std::string database) noexcept : guard_(std::move(guard)), database_(std::move(database))
{
}

SqlTransaction::~SqlTransaction() noexcept
{
  if (open_)
  {
    rollback();
  }
}

std::optional<Failure> SqlTransaction::begin(const std::chrono::milliseconds lockTimeout) noexcept
{
  if (const std::optional<Failure> begun = execute("BEGIN"))
  {
    return begun;
  }
  open_ = true;
  if (const std::optional<Failure> timeout = execute("SET LOCAL lock_timeout = '" + std::to_string(lockTimeout.count()) + "ms'"))
  {
    rollback();
    return timeout;
  }
  return std::nullopt;
}

std::optional<Failure> SqlTransaction::commit() noexcept
{
  if (const std::optional<Failure> committed = execute("COMMIT"))
  {
    rollback();
    return committed;
  }
  open_ = false;
  return std::nullopt;
}

void SqlTransaction::rollback() noexcept
{
  open_ = false;
  execute("ROLLBACK");
}

std::optional<Failure> SqlTransaction::execute(const std::string& sql) noexcept
{
  return guarded(
    [this, &sql]() -> std::optional<Failure>
    {
      connection().execute(sql);
      return std::nullopt;
    });
}

std::optional<Failure> SqlTransaction::guarded(const std::function<std::optional<Failure>()>& work) const noexcept
{
  try // nothrow: sqlpp11
  {
    return work();
  }
  catch (const sqlpp::postgresql::broken_connection& error)
  {
    return unavailable(database_ + " connection: " + error.what());
  }
  catch (const sqlpp::postgresql::sql_error& error)
  {
    return retryable(error.what()) ? unavailable(database_ + " busy: " + error.what()) : internal(database_ + ": " + error.what());
  }
  catch (const std::exception& error)
  {
    return internal(database_ + ": " + error.what());
  }
}

sqlpp::postgresql::connection& SqlTransaction::connection() noexcept
{
  return *guard_;
}

bool SqlTransaction::retryable(const std::string& message) noexcept
{
  return message.find("deadlock detected") != std::string::npos || message.find("could not serialize access") != std::string::npos ||
         message.find("lock timeout") != std::string::npos || message.find("canceling statement due to lock timeout") != std::string::npos;
}

} // namespace boxpp
