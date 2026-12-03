#include <boxpp/service/RedisClient.hpp>

#include <chrono>
#include <stdexcept>

#include <spdlog/spdlog.h>

namespace boxpp
{

RedisClient::RedisClient(RedisSettings::CPtr settings)
  : settings_(std::move(settings))
{
}

RedisClient::~RedisClient()
{
  disconnect();
}

bool RedisClient::connect()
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

  try
  {
    auto redis = std::make_unique<sw::redis::Redis>(connection, pool);
    redis->ping(); // the pool connects lazily: make sure the server is there now
    redis_ = std::move(redis);
    spdlog::info("Redis connection pool established: {}:{} (db: {}, pool size: {})",
                 connection.host,
                 connection.port,
                 connection.db,
                 pool.size);
    return true;
  }
  catch (const sw::redis::Error& e)
  {
    spdlog::error("Failed to connect to Redis at {}:{} (db: {}): {}", connection.host, connection.port, connection.db, e.what());
    return false;
  }
}

void RedisClient::disconnect()
{
  if (redis_)
  {
    redis_.reset();
    spdlog::info("Redis connection pool closed");
  }
}

bool RedisClient::isConnected() const
{
  return static_cast<bool>(redis_);
}

sw::redis::Redis& RedisClient::getClient()
{
  if (!redis_)
  {
    throw std::logic_error("RedisClient::getClient() before connect() succeeded");
  }
  return *redis_;
}

const sw::redis::Redis& RedisClient::getClient() const
{
  if (!redis_)
  {
    throw std::logic_error("RedisClient::getClient() before connect() succeeded");
  }
  return *redis_;
}

} // namespace boxpp
