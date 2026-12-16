#include <boxpp/CheckedAccess.hpp>
#include <boxpp/service/databases/PostgresClient.hpp>
#include <spdlog/spdlog.h>

namespace boxpp
{

PostgresClient::PostgresClient(const DbSettings::CPtr settings) noexcept
  : host_(settings->host())
  , user_(settings->user())
  , password_(settings->password())
  , database_(settings->database())
  , port_(settings->port())
  , debugOn_(settings->debug_on())
  , poolSize_(settings->pool_size())
{
}

PostgresClient::~PostgresClient() noexcept
{
  disconnect();
}

std::shared_ptr<sqlpp::postgresql::connection> PostgresClient::createConnection(std::string& error) noexcept
{
  const std::shared_ptr<sqlpp::postgresql::connection_config> config = std::make_shared<sqlpp::postgresql::connection_config>();
  config->host                                                       = host_;
  config->user                                                       = user_;
  config->password                                                   = password_;
  config->dbname                                                     = database_;
  config->port                                                       = port_;
  config->debug                                                      = debugOn_;

  try // nothrow: sqlpp11
  {
    return std::make_shared<sqlpp::postgresql::connection>(config);
  }
  catch (const std::exception& e)
  {
    error = e.what();
    return nullptr;
  }
}

bool PostgresClient::connect() noexcept
{
  const std::lock_guard<std::mutex> lock(poolMutex_);

  if (connected_)
  {
    return true;
  }

  pool_.clear();
  availableConnections_.clear();
  for (std::uint64_t i = 0; i < poolSize_; ++i)
  {
    std::string error;
    const std::shared_ptr<sqlpp::postgresql::connection> connection = createConnection(error);
    if (!connection)
    {
      spdlog::error("Failed to create PostgreSQL connection pool: {}", error);
      pool_.clear();
      availableConnections_.clear();
      return false;
    }

    pool_.push_back(connection);
    availableConnections_.push_back(connection);
  }

  connected_ = true;
  spdlog::info("PostgreSQL connection pool established: {}@{}:{}/{} (pool size: {})", user_, host_, port_, database_, poolSize_);
  return true;
}

void PostgresClient::disconnect() noexcept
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

bool PostgresClient::isConnected() const noexcept
{
  const std::lock_guard<std::mutex> lock(poolMutex_);
  return connected_;
}

std::optional<PostgresConnectionGuard> PostgresClient::acquireConnection() noexcept
{
  std::unique_lock<std::mutex> lock(poolMutex_);

  poolCondition_.wait(lock,
                      [this]
                      {
                        return !availableConnections_.empty() || !connected_;
                      });

  std::shared_ptr<sqlpp::postgresql::connection>* const last = lastOf(availableConnections_);
  if (!connected_ || last == nullptr)
  {
    return std::nullopt;
  }

  const std::shared_ptr<sqlpp::postgresql::connection> connection = std::move(*last);
  availableConnections_.pop_back();

  return PostgresConnectionGuard(connection,
                                 [this](std::shared_ptr<sqlpp::postgresql::connection> released)
                                 {
                                   releaseConnection(std::move(released));
                                 });
}

void PostgresClient::releaseConnection(std::shared_ptr<sqlpp::postgresql::connection> connection) noexcept
{
  const std::lock_guard<std::mutex> lock(poolMutex_);
  if (!connected_)
  {
    return; // pool was closed while the connection was lent out
  }

  availableConnections_.push_back(std::move(connection));
  poolCondition_.notify_one();
}

bool PostgresClient::execute(const std::string& query) noexcept
{
  std::optional<PostgresConnectionGuard> connection = acquireConnection();
  if (!connection)
  {
    spdlog::error("Cannot execute query: not connected to PostgreSQL");
    return false;
  }

  try // nothrow: sqlpp11
  {
    (*connection)->execute(query);
  }
  catch (const std::exception& e)
  {
    spdlog::error("PostgreSQL query failed: {}", e.what());
    return false;
  }

  return true;
}

} // namespace boxpp
