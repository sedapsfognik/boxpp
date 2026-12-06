#include <stdexcept>

#include <boxpp/service/PostgresClient.hpp>
#include <spdlog/spdlog.h>

namespace boxpp
{

PostgresClient::PostgresClient(const DbSettings::CPtr settings)
  : host_(settings->host())
  , user_(settings->user())
  , password_(settings->password())
  , database_(settings->database())
  , port_(settings->port())
  , debugOn_(settings->debug_on())
  , poolSize_(settings->pool_size())
{
}

PostgresClient::~PostgresClient()
{
  disconnect();
}

std::shared_ptr<sqlpp::postgresql::connection> PostgresClient::createConnection()
{
  const auto config = std::make_shared<sqlpp::postgresql::connection_config>();
  config->host      = host_;
  config->user      = user_;
  config->password  = password_;
  config->dbname    = database_;
  config->port      = port_;
  config->debug     = debugOn_;

  return std::make_shared<sqlpp::postgresql::connection>(config);
}

bool PostgresClient::connect()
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
    spdlog::info("PostgreSQL connection pool established: {}@{}:{}/{} (pool size: {})", user_, host_, port_, database_, poolSize_);
    return true;
  }
  catch (const std::exception& e)
  {
    spdlog::error("Failed to create PostgreSQL connection pool: {}", e.what());
    connected_ = false;
    pool_.clear();
    availableConnections_.clear();
    return false;
  }
}

void PostgresClient::disconnect()
{
  const std::lock_guard<std::mutex> lock(poolMutex_);

  if (connected_)
  {
    pool_.clear();
    availableConnections_.clear();
    connected_ = false;
    poolCondition_.notify_all();
    spdlog::info("PostgreSQL connection pool closed");
  }
}

bool PostgresClient::isConnected() const
{
  const std::lock_guard<std::mutex> lock(poolMutex_);
  return connected_;
}

PostgresConnectionGuard PostgresClient::acquireConnection()
{
  std::unique_lock<std::mutex> lock(poolMutex_);

  poolCondition_.wait(lock,
                      [this]
                      {
                        return !availableConnections_.empty() || !connected_;
                      });

  if (!connected_)
  {
    throw std::runtime_error("PostgreSQL connection pool not initialized");
  }

  const auto conn = availableConnections_.back();
  availableConnections_.pop_back();

  return PostgresConnectionGuard(conn,
                                 [this](auto c)
                                 {
                                   releaseConnection(c);
                                 });
}

void PostgresClient::releaseConnection(std::shared_ptr<sqlpp::postgresql::connection> conn)
{
  const std::lock_guard<std::mutex> lock(poolMutex_);
  if (!connected_)
  {
    return; // pool was closed while the connection was lent out
  }
  availableConnections_.push_back(std::move(conn));
  poolCondition_.notify_one();
}

bool PostgresClient::execute(const std::string& query)
{
  if (!isConnected())
  {
    spdlog::error("Cannot execute query: not connected to PostgreSQL");
    return false;
  }

  try
  {
    auto conn = acquireConnection();
    conn->execute(query);
    return true;
  }
  catch (const std::exception& e)
  {
    spdlog::error("PostgreSQL query failed: {}", e.what());
    return false;
  }
}

} // namespace boxpp
