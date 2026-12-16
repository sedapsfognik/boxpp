#include <string>

#include <boxpp/service/storage/StorageFailures.hpp>
#include <boxpp/service/storage/postgres/PostgresFailures.hpp>
#include <sqlpp11/postgresql/exception.h>

namespace boxpp
{

StorageFailure postgresFailure(const std::string_view database, const std::exception& error) noexcept
{
  const std::string message = error.what();
  const std::string name(database);
  if (dynamic_cast<const sqlpp::postgresql::broken_connection*>(&error))
  {
    return storageFailure(StorageFault::Failed, name + " connection: " + message);
  }

  if (dynamic_cast<const sqlpp::postgresql::unique_violation*>(&error))
  {
    return storageFailure(StorageFault::Duplicate, name + ": " + message);
  }

  if (!dynamic_cast<const sqlpp::postgresql::sql_error*>(&error))
  {
    return storageFailure(StorageFault::Failed, name + ": " + message);
  }

  if (deadTransaction(message))
  {
    return storageFailure(StorageFault::Retryable, name + " busy: " + message);
  }

  return lockTimedOut(message) ? storageFailure(StorageFault::Failed, name + " busy: " + message)
                               : storageFailure(StorageFault::Rejected, name + ": " + message);
}

bool deadTransaction(const std::string& message) noexcept
{
  return message.find("deadlock detected") != std::string::npos || message.find("could not serialize access") != std::string::npos;
}

bool lockTimedOut(const std::string& message) noexcept
{
  return message.find("lock timeout") != std::string::npos;
}

} // namespace boxpp
