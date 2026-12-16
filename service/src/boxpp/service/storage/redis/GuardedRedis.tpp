#pragma once

#include <exception>

#include <boxpp/service/storage/redis/RedisFailures.hpp>

namespace boxpp
{

template<typename T>
StorageResult<T> guardedRedis(const std::string_view store, const std::function<StorageResult<T>()>& work) noexcept
{
  try // nothrow: redis++
  {
    return work();
  }
  catch (const std::exception& error)
  {
    return StorageResult<T>::fail(redisFailure(store, error));
  }
}

} // namespace boxpp
