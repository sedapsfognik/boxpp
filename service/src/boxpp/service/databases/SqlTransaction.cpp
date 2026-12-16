#include <exception>
#include <utility>

#include <boxpp/Fatal.hpp>
#include <boxpp/service/Failures.hpp>
#include <boxpp/service/databases/SqlTransaction.hpp>
#include <boxpp/service/outbox/Outbox.hpp>
#include <boxpp/service/outbox/PostgresOutboxStore.hpp>
#include <boxpp/service/rmq/RmqClient.hpp>
#include <sqlpp11/postgresql/exception.h>

namespace boxpp
{

SqlTransaction::SqlTransaction(PostgresConnectionGuard guard, std::string database) noexcept : guard_(std::move(guard)), database_(std::move(database))
{
}

SqlTransaction::SqlTransaction(PostgresConnectionGuard guard, std::string database, const Outbox& outbox) noexcept
  : guard_(std::move(guard))
  , database_(std::move(database))
  , outbox_(&outbox)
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

  open_                                   = false;
  const std::vector<std::int64_t> written = std::exchange(written_, {});
  if (outbox_ && !written.empty())
  {
    outbox_->deliverAfterCommit(*this, written);
  }

  return std::nullopt;
}

void SqlTransaction::rollback() noexcept
{
  open_ = false;
  written_.clear();
  execute("ROLLBACK");
}

RmqAtLeastOnce SqlTransaction::atLeastOnce(const RmqClient& rmq, std::optional<std::string> orderingKey) noexcept
{
  return RmqAtLeastOnce(*this, rmq.name(), std::move(orderingKey));
}

std::optional<Failure> SqlTransaction::writeCall(const NewOutboxCallData& call) noexcept
{
  if (!outbox_ || !open_)
  {
    fatal(database_ + ": an at-least-once call is written inside a transaction begun with the service's Outbox (" + call.client() + " " + call.endpoint() +
          ")");
  }

  const Outcome<std::int64_t> written = PostgresOutboxStore(*this).add(call);
  if (!written.value)
  {
    return written.failure.value_or(internal(database_ + ": an at-least-once call wasn't written"));
  }

  written_.push_back(*written.value);
  return std::nullopt;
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

const std::string& SqlTransaction::database() const noexcept
{
  return database_;
}

bool SqlTransaction::retryable(const std::string& message) noexcept
{
  return message.find("deadlock detected") != std::string::npos || message.find("could not serialize access") != std::string::npos ||
         message.find("lock timeout") != std::string::npos || message.find("canceling statement due to lock timeout") != std::string::npos;
}

} // namespace boxpp
