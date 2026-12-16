#include <chrono>

#include <boxpp/Fatal.hpp>
#include <boxpp/service/databases/RedisClient.hpp>
#include <spdlog/spdlog.h>

namespace boxpp
{

RedisClient::RedisClient(RedisSettings::CPtr settings) noexcept : settings_(std::move(settings))
{
}

RedisClient::~RedisClient() noexcept
{
  disconnect();
}

bool RedisClient::connect() noexcept
{
  sw::redis::ConnectionOptions connection;
  connection.host            = settings_->host();
  connection.port            = settings_->port();
  connection.db              = settings_->db();
  connection.connect_timeout = std::chrono::seconds(5);
  if (!settings_->password().empty())
  {
    connection.password = settings_->password();
  }

  sw::redis::ConnectionPoolOptions pool;
  pool.size         = settings_->pool_size() > 0 ? settings_->pool_size() : 1;
  pool.wait_timeout = std::chrono::seconds(5); // a command waits at most this long for a free connection

  try // nothrow: redis++
  {
    auto redis = std::make_unique<sw::redis::Redis>(connection, pool);
    redis->ping(); // the pool connects lazily: make sure the server is there now
    redis_ = std::move(redis);
    spdlog::info("Redis connection pool established: {}:{} (db: {}, pool size: {})", connection.host, connection.port, connection.db, pool.size);
    return true;
  }
  catch (const std::exception& e)
  {
    spdlog::error("Failed to connect to Redis at {}:{} (db: {}): {}", connection.host, connection.port, connection.db, e.what());
    return false;
  }
}

void RedisClient::disconnect() noexcept
{
  if (redis_)
  {
    redis_.reset();
    spdlog::info("Redis connection pool closed");
  }
}

bool RedisClient::isConnected() const noexcept
{
  return static_cast<bool>(redis_);
}

sw::redis::Redis& RedisClient::getClient() noexcept
{
  if (!redis_)
  {
    fatal("RedisClient::getClient() before connect() succeeded");
  }

  return *redis_;
}

const sw::redis::Redis& RedisClient::getClient() const noexcept
{
  if (!redis_)
  {
    fatal("RedisClient::getClient() before connect() succeeded");
  }

  return *redis_;
}

} // namespace boxpp
