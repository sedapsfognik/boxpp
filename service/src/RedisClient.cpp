#include <boxpp/service/RedisClient.hpp>

#include <spdlog/spdlog.h>

namespace boxpp
{

RedisClient::RedisClient(RedisSettings::CPtr settings)
  : host_(settings->host()), port_(settings->port()), password_(settings->password()), db_(settings->db()), poolSize_(settings->pool_size())
{
}

RedisClient::~RedisClient()
{
  disconnect();
}

bool RedisClient::connect()
{
  try
  {
    // Connect to Redis server
    client_.connect(host_,
                    port_,
                    [this](const std::string& host, std::size_t port, cpp_redis::connect_state status)
                    {
                      if (status == cpp_redis::connect_state::dropped)
                      {
                        spdlog::error("Redis connection dropped: {}:{}", host, port);
                        connected_ = false;
                      }
                    });

    // Authenticate if password is provided
    if (!password_.empty())
    {
      auto reply = client_.auth(password_);
      client_.sync_commit();

      if (reply.get().is_error())
      {
        spdlog::error("Redis authentication failed: {}", reply.get().as_string());
        return false;
      }
    }

    // Select database
    if (db_ != 0)
    {
      auto reply = client_.select(db_);
      client_.sync_commit();

      if (reply.get().is_error())
      {
        spdlog::error("Redis database selection failed: {}", reply.get().as_string());
        return false;
      }
    }

    // Test connection with PING
    auto reply = client_.ping();
    client_.sync_commit();

    if (reply.get().is_error())
    {
      spdlog::error("Redis PING failed: {}", reply.get().as_string());
      return false;
    }

    connected_ = true;
    spdlog::info("Redis connection established: {}:{} (db: {})", host_, port_, db_);
    return true;
  }
  catch (const std::exception& e)
  {
    spdlog::error("Failed to connect to Redis: {}", e.what());
    connected_ = false;
    return false;
  }
}

void RedisClient::disconnect()
{
  if (connected_)
  {
    client_.disconnect();
    connected_ = false;
    spdlog::info("Redis connection closed");
  }
}

bool RedisClient::isConnected() const
{
  return connected_;
}

} // namespace boxpp
