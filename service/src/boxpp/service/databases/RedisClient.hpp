#pragma once

#include <memory>
#include <string>

#include <settings/RedisSettings.hpp>
#include <sw/redis++/redis++.h>

namespace boxpp
{

/**
 * @brief A Redis resource: a redis-plus-plus connection pool
 *
 * One per `resources.redis` name (its field in the service's settings model). connect() creates a pool
 * of `pool_size` connections to the configured server and database and checks
 * it with PING. getClient() is the sw::redis::Redis object, safe to use from
 * any thread (handlers, chron jobs): every command borrows a connection from
 * the pool for its duration.
 *
 *   auto& redis = getCacheRedis().getClient();
 *   redis.set("key", "value");
 *   auto count = redis.incr("counter");
 *
 * The redis/redis_plus_plus adapters read and write models as Redis hashes:
 * RedisHashReader(redis, key), RedisHashWriter(redis, key).
 */
class RedisClient
{
public:
  explicit RedisClient(RedisSettings::CPtr settings) noexcept;
  ~RedisClient() noexcept;

  RedisClient(const RedisClient&)            = delete;
  RedisClient& operator=(const RedisClient&) = delete;

  /// Creates the pool and checks it with PING; false (error logged) when the
  /// server cannot be reached or rejects the password / database.
  bool connect() noexcept;

  /// Closes every pooled connection.
  void disconnect() noexcept;

  bool isConnected() const noexcept;

  /// The pool. Before connect() succeeded it is a programming error: boxpp::fatal.
  sw::redis::Redis& getClient() noexcept;
  const sw::redis::Redis& getClient() const noexcept;

private:
  RedisSettings::CPtr settings_;
  std::unique_ptr<sw::redis::Redis> redis_;
};

} // namespace boxpp
