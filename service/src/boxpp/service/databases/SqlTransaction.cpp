#include <exception>
#include <utility>

#include <boxpp/Fatal.hpp>
#include <boxpp/service/ServiceErrors.hpp>
#include <boxpp/service/databases/SqlTransaction.hpp>
#include <boxpp/service/outbox/Outbox.hpp>
#include <boxpp/service/rmq/RmqClient.hpp>
#include <boxpp/service/storage/StorageResultAccess.hpp>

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

StorageResult<void> SqlTransaction::begin(const std::chrono::milliseconds lockTimeout) noexcept
{
  if (const StorageResult<void> begun = execute("BEGIN"); !begun.ok())
  {
    return begun;
  }

  open_ = true;
  if (const StorageResult<void> timeout = execute("SET LOCAL lock_timeout = '" + std::to_string(lockTimeout.count()) + "ms'"); !timeout.ok())
  {
    rollback();
    return timeout;
  }

  return StorageResult<void>::of();
}

StorageResult<void> SqlTransaction::commit() noexcept
{
  // The at-least-once calls, in one statement before COMMIT: they commit with the business rows or not at all.
  const std::vector<NewOutboxCallData> calls = std::exchange(toWrite_, {});

  const StorageResult<std::vector<OutboxStore::Written>> written =
    outbox_ && !calls.empty() ? outbox_->write(*this, calls) : StorageResult<std::vector<OutboxStore::Written>>::of({});

  const std::vector<OutboxStore::Written>* const stored = valueOf(written);
  if (!stored)
  {
    rollback();
    return StorageResult<void>::ofError(errorOf(written));
  }

  if (const StorageResult<void> committed = execute("COMMIT"); !committed.ok())
  {
    rollback();
    return committed;
  }

  open_ = false;
  std::vector<OutboxCallData> due;
  for (const OutboxStore::Written& call : *stored)
  {
    if (!call.held)
    {
      due.push_back(call.call);
    }
  }

  if (outbox_ && !due.empty())
  {
    outbox_->deliverAfterCommit(*this, due);
  }

  return StorageResult<void>::of();
}

void SqlTransaction::rollback() noexcept
{
  open_ = false;
  toWrite_.clear();
  execute("ROLLBACK");
}

RmqAtLeastOnce SqlTransaction::atLeastOnce(const RmqClient& rmq, std::optional<std::string> orderingKey) noexcept
{
  return RmqAtLeastOnce(*this, rmq.name(), std::move(orderingKey));
}

std::optional<ServiceError> SqlTransaction::writeCall(const NewOutboxCallData& call) noexcept
{
  if (!outbox_ || !open_)
  {
    fatal(database_ + ": an at-least-once call is written inside a transaction begun with the service's Outbox (" + call.client() + " " + call.endpoint() +
          ")");
  }

  toWrite_.push_back(call);
  return std::nullopt;
}

StorageResult<void> SqlTransaction::execute(const std::string& sql) noexcept
{
  return guarded(
    [this, &sql]() -> StorageResult<void>
    {
      connection().execute(sql);
      return StorageResult<void>::of();
    });
}

StorageResult<void> SqlTransaction::guarded(const std::function<StorageResult<void>()>& work) const noexcept
{
  return guardedPostgres<void>(database_, work);
}

sqlpp::postgresql::connection& SqlTransaction::connection() noexcept
{
  if (!guard_)
  {
    fatal(database_ + ": a statement after the connection went back to its pool (SqlTransaction::release)");
  }

  return **guard_;
}

void SqlTransaction::release() noexcept
{
  if (open_)
  {
    fatal(database_ + ": the connection of an open transaction given back (SqlTransaction::release)");
  }

  guard_.reset();
}

const std::string& SqlTransaction::database() const noexcept
{
  return database_;
}

} // namespace boxpp
