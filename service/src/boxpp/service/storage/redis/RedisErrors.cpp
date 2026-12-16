#include <string>

#include <boxpp/service/storage/StorageErrors.hpp>
#include <boxpp/service/storage/redis/RedisErrors.hpp>
#include <sw/redis++/errors.h>

namespace boxpp
{

StorageError redisError(const std::string_view store, const std::exception& error) noexcept
{
  const std::string message = std::string(store) + ": " + error.what();
  if (dynamic_cast<const sw::redis::ReplyError*>(&error))
  {
    return storageError(StorageErrorType::Rejected, message);
  }

  return dynamic_cast<const sw::redis::WatchError*>(&error) ? storageError(StorageErrorType::Retryable, message)
                                                            : storageError(StorageErrorType::Unavailable, message);
}

} // namespace boxpp
