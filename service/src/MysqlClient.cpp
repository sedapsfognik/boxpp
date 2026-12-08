#include <boxpp/service/MysqlClient.hpp>
#include <spdlog/spdlog.h>

namespace boxpp
{

MysqlClient::MysqlClient(const DbSettings::CPtr settings)
  : host_(settings->host())
  , user_(settings->user())
  , password_(settings->password())
  , database_(settings->database())
  , port_(settings->port())
  , debugOn_(settings->debug_on())
  , poolSize_(settings->pool_size())
{
}

MysqlClient::~MysqlClient()
{
  disconnect();
}

std::shared_ptr<sqlpp::mysql::connection> MysqlClient::createConnection()
{
  const auto config      = std::make_shared<sqlpp::mysql::connection_config>();
  config->host           = host_;
  config->user           = user_;
  config->password       = password_;
  config->database       = database_;
  config->port           = port_;
  config->debug          = debugOn_;
  config->auto_reconnect = false; // Disable deprecated MYSQL_OPT_RECONNECT

  auto conn = std::make_shared<sqlpp::mysql::connection>(config);

  return conn;
}

bool MysqlClient::connect()
{
  const std::lock_guard<std::mutex> lock(poolMutex_);

  if (connected_)
  {
    return true;
  }

  try
  {
    pool_.clear();
    availableConnections_.clear();

    for (std::uint64_t i = 0; i < poolSize_; ++i)
    {
      const auto conn = createConnection();
      pool_.push_back(conn);
      availableConnections_.push_back(conn);
    }

    connected_ = true;
    spdlog::info("MySQL connection pool established: {}@{}:{}/{} (pool size: {})", user_, host_, port_, database_, poolSize_);
    return true;
  }
  catch (const sqlpp::exception& e)
  {
    spdlog::error("Failed to create MySQL connection pool: {}", e.what());
    connected_ = false;
    pool_.clear();
    availableConnections_.clear();
    return false;
  }
  catch (const std::exception& e)
  {
    spdlog::error("Failed to create MySQL connection pool: {}", e.what());
    connected_ = false;
    pool_.clear();
    availableConnections_.clear();
    return false;
  }
}

void MysqlClient::disconnect()
{
  const std::lock_guard<std::mutex> lock(poolMutex_);

  if (connected_)
  {
    pool_.clear();
    availableConnections_.clear();
    connected_ = false;
    spdlog::info("MySQL connection pool closed");
  }
}

bool MysqlClient::isConnected() const
{
  const std::lock_guard<std::mutex> lock(const_cast<std::mutex&>(poolMutex_));
  return connected_;
}

MysqlConnectionGuard MysqlClient::acquireConnection()
{
  std::unique_lock<std::mutex> lock(poolMutex_);

  poolCondition_.wait(lock,
                      [this]
                      {
                        return !availableConnections_.empty() || !connected_;
                      });

  if (!connected_)
  {
    throw std::runtime_error("MySQL connection pool not initialized");
  }

  if (availableConnections_.empty())
  {
    throw std::runtime_error("No available MySQL connections in pool");
  }

  const auto conn = availableConnections_.back();
  availableConnections_.pop_back();

  return MysqlConnectionGuard(conn,
                              [this](auto c)
                              {
                                releaseConnection(c);
                              });
}

void MysqlClient::releaseConnection(const std::shared_ptr<sqlpp::mysql::connection> conn)
{
  const std::lock_guard<std::mutex> lock(poolMutex_);
  availableConnections_.push_back(conn);
  poolCondition_.notify_one();
}

bool MysqlClient::execute(const std::string& query)
{
  if (!isConnected())
  {
    spdlog::error("Cannot execute query: not connected to MySQL");
    return false;
  }

  try
  {
    auto conn = acquireConnection();
    conn->execute(query);
    return true;
  }
  catch (const sqlpp::exception& e)
  {
    spdlog::error("MySQL query failed: {}", e.what());
    return false;
  }
  catch (const std::exception& e)
  {
    spdlog::error("MySQL query failed: {}", e.what());
    return false;
  }
}

} // namespace boxpp
