#include <cstdint>
#include <errmsg.h>
#include <string>

#include <boxpp/service/storage/StorageErrors.hpp>
#include <boxpp/service/storage/mysql/MysqlErrors.hpp>

#include <mysqld_error.h>

namespace boxpp
{

namespace
{

// MySQL's error numbers: the server's are below CR_MIN_ERROR (2000), the client library's (a lost or
// refused connection) from CR_MIN_ERROR to CR_MAX_ERROR.
StorageErrorType errorTypeOf(const std::uint32_t code) noexcept
{
  if (code == ER_DUP_ENTRY || code == ER_DUP_ENTRY_WITH_KEY_NAME)
  {
    return StorageErrorType::Duplicate;
  }

  if (code == ER_LOCK_DEADLOCK)
  {
    return StorageErrorType::Retryable;
  }

  const bool serverRefused = code != 0 && code != ER_LOCK_WAIT_TIMEOUT && code < CR_MIN_ERROR;
  return serverRefused ? StorageErrorType::Rejected : StorageErrorType::Unavailable;
}

} // namespace

StorageError mysqlError(const std::string_view database, sqlpp::mysql::connection& connection, const std::exception& error) noexcept
{
  const std::uint32_t code    = mysql_errno(connection.native_handle()); // unsigned int: the C API's
  const StorageErrorType type = errorTypeOf(code);
  const std::string what      = code == ER_LOCK_WAIT_TIMEOUT || code == ER_LOCK_DEADLOCK ? " busy: " : ": ";
  return storageError(type, std::string(database) + what + error.what());
}

} // namespace boxpp
