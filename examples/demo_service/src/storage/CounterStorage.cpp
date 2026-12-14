#include "src/storage/CounterStorage.hpp"

#include <exception>

#include <boxpp/service/databases/RedisClient.hpp>

namespace demo::storage
{

Counted increment(DemoService& service, const std::string& key) noexcept
{
  try // nothrow: redis++
  {
    return Counted{
      .value = service.cacheRedis().getClient().incr(key),
      .error = std::nullopt,
    };
  }
  catch (const std::exception& e)
  {
    return Counted{
      .value = 0,
      .error = std::string("redis error: ") + e.what(),
    };
  }
}

} // namespace demo::storage
