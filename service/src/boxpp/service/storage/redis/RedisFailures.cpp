#include <string>

#include <boxpp/service/storage/StorageFailures.hpp>
#include <boxpp/service/storage/redis/RedisFailures.hpp>
#include <sw/redis++/errors.h>

namespace boxpp
{

StorageFailure redisFailure(const std::string_view store, const std::exception& error) noexcept
{
  const std::string message = std::string(store) + ": " + error.what();
  if (dynamic_cast<const sw::redis::ReplyError*>(&error))
  {
    return storageFailure(StorageFault::Rejected, message);
  }

  return dynamic_cast<const sw::redis::WatchError*>(&error) ? storageFailure(StorageFault::Retryable, message) : storageFailure(StorageFault::Failed, message);
}

} // namespace boxpp
