#include <string>

#include <boxpp/CheckedAccess.hpp>
#include <boxpp/service/storage/StorageFailures.hpp>
#include <boxpp/service/storage/postgres/PostgresFailures.hpp>
#include <sqlpp11/postgresql/exception.h>

#include <string_view>

namespace boxpp
{

StorageFailure postgresFailure(const std::string_view database, const std::exception& error) noexcept
{
  const std::string message = error.what();
  const std::string name(database);
  if (dynamic_cast<const sqlpp::postgresql::broken_connection*>(&error) || lostConnection(message))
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

bool lostConnection(const std::string& message) noexcept
{
  // The server's (57P01 and its kin) and libpq's own words for a connection that is gone, over TCP or SSL.
  for (const char* const gone :
       {"terminating connection", "closed unexpectedly", "no connection to the server", "could not receive data from server", "could not send data to server"})
  {
    if (message.find(gone) != std::string::npos)
    {
      return true;
    }
  }

  return false;
}

StorageFault postgresFault(const std::string_view sqlState) noexcept
{
  if (sqlState == "23505") // unique_violation
  {
    return StorageFault::Duplicate;
  }

  if (sqlState == "40P01" || sqlState == "40001") // deadlock_detected, serialization_failure: retried whole, it may pass
  {
    return StorageFault::Retryable;
  }

  // lock_not_available (the row stayed busy), connection_exception (08…), operator_intervention (57…)
  const std::string_view sqlClass = slice(sqlState, 0, 2);
  return sqlState == "55P03" || sqlClass == "08" || sqlClass == "57" ? StorageFault::Failed : StorageFault::Rejected;
}

} // namespace boxpp
