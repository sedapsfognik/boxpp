#pragma once

#include <memory>
#include <string>

#include <settings/RedisSettings.hpp>

#include <cpp_redis/cpp_redis>

namespace boxpp
{

/**
 * @brief Redis client wrapper with connection pooling
 *
 * Manages Redis connections using the cppredis library.
 * Provides thread-safe access to Redis operations.
 */
class RedisClient
{
public:
  explicit RedisClient(RedisSettings::CPtr settings);
  ~RedisClient();

  RedisClient(const RedisClient&)            = delete;
  RedisClient& operator=(const RedisClient&) = delete;

  /**
   * @brief Connect to Redis server
   * @return true if connection successful, false otherwise
   */
  bool connect();

  /**
   * @brief Disconnect from Redis server
   */
  void disconnect();

  bool isConnected() const;

  cpp_redis::client& getClient()
  {
    return client_;
  }
  const cpp_redis::client& getClient() const
  {
    return client_;
  }

private:
  std::string host_;
  std::size_t port_;
  std::string password_;
  int32_t db_;
  std::size_t poolSize_;
  cpp_redis::client client_;
  bool connected_ = false;
};

} // namespace boxpp
