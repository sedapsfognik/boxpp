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
  if (const StorageResult<void> committed = execute("COMMIT"); !committed.ok())
  {
    rollback();
    return committed;
  }

  open_                                 = false;
  const std::vector<OutboxCallData> due = std::exchange(toSend_, {});
  keysHeld_.clear();
  if (outbox_ && !due.empty())
  {
    outbox_->deliverAfterCommit(*this, due);
  }

  return StorageResult<void>::of();
}

void SqlTransaction::rollback() noexcept
{
  open_ = false;
  toSend_.clear();
  keysHeld_.clear();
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

  // A key this transaction wrote a call of already: held back as that one was (its own row mustn't hold
  // the later ones back; they go after it, in the same batch).
  const std::optional<std::string>& key             = call.ordering_key();
  const auto earlier                                = key ? keysHeld_.find(*key) : keysHeld_.end();
  const std::optional<bool> held                    = earlier != keysHeld_.end() ? std::optional<bool>(earlier->second) : std::nullopt;
  const StorageResult<OutboxStore::Written> written = outbox_->write(*this, call, held);
  const OutboxStore::Written* const stored          = valueOf(written);
  if (!stored)
  {
    return asServiceError(errorOf(written));
  }

  if (key)
  {
    keysHeld_.insert_or_assign(*key, stored->held);
  }

  if (!stored->held)
  {
    toSend_.push_back(stored->call);
  }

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
