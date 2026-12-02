#pragma once

#include <boxpp/service/Logger.hpp>
#include <boxpp/service/MysqlClient.hpp>
#include <boxpp/service/PostgresClient.hpp>
#include <boxpp/service/RmqClient.hpp>
#ifdef BOXPP_WITH_REDIS
#include <boxpp/service/RedisClient.hpp>
#endif
#include <boxpp/service/WsServer.hpp>
#include <boxpp/service/TgBotClient.hpp>
#include <boxpp/service/HttpService.hpp>
#include <boxpp/service/ChronScheduler.hpp>
#include <boxpp/service/ServiceLifecycle.hpp>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>

#include <settings/BaseSettings.hpp>
#include <settings/DbSettings.hpp>
#include <settings/HttpSettings.hpp>
#include <settings/RmqSettings.hpp>
#include <settings/RedisSettings.hpp>
#include <settings/TgBotSettings.hpp>
#include <settings/WsSettings.hpp>

namespace boxpp
{

/**
 * @brief Abstract base class for all services
 *
 * Integrates ServiceLifecycle, Logger, and provides virtual hooks for
 * service-specific initialization and shutdown logic.
 *
 * Derived classes should:
 * 1. Override onInit() for service-specific initialization
 * 2. Override onShutdown() for service-specific cleanup
 * 3. Call start() to begin the service lifecycle
 * 4. Use spdlog:: functions for logging (logger is registered as default)
 */
class BaseService
{
public:
  explicit BaseService(BaseSettings::CPtr baseSettings,
                       HttpSettings::CPtr httpSettings,
                       RedisSettings::CPtr redisSettings,
                       DbSettings::CPtr dbSettings,
                       RmqSettings::CPtr rabbitMQSettings,
                       WsSettings::CPtr wsSettings,
                       TgBotSettings::CPtr tgBotSettings,
                       DbSettings::CPtr postgresSettings = nullptr)
    : baseSettings_(baseSettings)
    , httpSettings_(httpSettings)
    , redisSettings_(redisSettings)
    , dbSettings_(dbSettings)
    , rabbitMQSettings_(rabbitMQSettings)
    , wsSettings_(wsSettings)
    , tgBotSettings_(tgBotSettings)
    , postgresSettings_(postgresSettings)
    , logger_(baseSettings->logs_folder(), baseSettings->service_name())
    , lifecycle_(baseSettings->crash_dumps_folder())
    , serviceName_(baseSettings->service_name())
  {
  }

  virtual ~BaseService();

  /**
   * @brief Start the service
   *
   * Initializes the lifecycle (crash handler, signals),
   * calls onInit(), and returns control to the caller.
   *
   * @return true if initialization successful, false otherwise
   */
  bool start();

  /**
   * @brief Stop the service
   *
   * Calls onShutdown() if not already called, then cleans up lifecycle.
   */
  void stop();

  bool isShutdownRequested() const;

  const std::string& getServiceName() const;

  BaseSettings::CPtr getBaseSettings() const
  {
    return baseSettings_;
  }

  HttpSettings::CPtr getHttpSettings() const
  {
    return httpSettings_;
  }

  WsSettings::CPtr getWsSettings() const
  {
    return wsSettings_;
  }

  TgBotSettings::CPtr getTgBotSettings() const
  {
    return tgBotSettings_;
  }

  RedisSettings::CPtr getRedisSettings() const
  {
    return redisSettings_;
  }

  DbSettings::CPtr getDbSettings() const
  {
    return dbSettings_;
  }

  DbSettings::CPtr getPostgresSettings() const
  {
    return postgresSettings_;
  }

  RmqSettings::CPtr getRmqClientSettings() const
  {
    return rabbitMQSettings_;
  }

  Logger& getLogger()
  {
    return logger_;
  }
  const Logger& getLogger() const
  {
    return logger_;
  }

  // -------------------------------------------------------------------------
  // Optional subsystems.
  //
  // The HTTP server, Redis, MySQL, PostgreSQL, RabbitMQ and the WebSocket server are each
  // created only when their settings section is present in the configuration
  // file. Use the isXxxEnabled() queries to check availability; the getXxx()
  // accessors throw std::logic_error if the subsystem was not configured,
  // turning a silent null dereference into a clear, actionable error.
  // -------------------------------------------------------------------------

  bool isHttpEnabled() const
  {
    return static_cast<bool>(httpServer_);
  }

  bool isRedisEnabled() const
  {
#ifdef BOXPP_WITH_REDIS
    return static_cast<bool>(redis_);
#else
    return false;
#endif
  }

  bool isMysqlEnabled() const
  {
    return static_cast<bool>(mysql_);
  }

  bool isPostgresEnabled() const
  {
    return static_cast<bool>(postgres_);
  }

  bool isRmqEnabled() const
  {
    return static_cast<bool>(rabbitmq_);
  }

  bool isWsEnabled() const
  {
    return static_cast<bool>(wsServer_);
  }

  bool isTgBotEnabled() const
  {
    return static_cast<bool>(tgBot_);
  }

  HttpServiceBase& getHttpServer()
  {
    if (!httpServer_)
    {
      throw std::logic_error("getHttpServer() called but the HTTP server is not configured (no 'http' settings) for "
                             "service '" +
                             serviceName_ + "'");
    }
    return *httpServer_;
  }
  const HttpServiceBase& getHttpServer() const
  {
    if (!httpServer_)
    {
      throw std::logic_error("getHttpServer() called but the HTTP server is not configured (no 'http' settings) for "
                             "service '" +
                             serviceName_ + "'");
    }
    return *httpServer_;
  }

#ifdef BOXPP_WITH_REDIS
  RedisClient& getRedis()
  {
    if (!redis_)
    {
      throw std::logic_error("getRedis() called but Redis is not configured (no 'redis' settings) for service '" +
                             serviceName_ + "'");
    }
    return *redis_;
  }
  const RedisClient& getRedis() const
  {
    if (!redis_)
    {
      throw std::logic_error("getRedis() called but Redis is not configured (no 'redis' settings) for service '" +
                             serviceName_ + "'");
    }
    return *redis_;
  }
#endif

  MysqlClient& getMysql()
  {
    if (!mysql_)
    {
      throw std::logic_error("getMysql() called but MySQL is not configured (no 'db' settings) for service '" +
                             serviceName_ + "'");
    }
    return *mysql_;
  }
  const MysqlClient& getMysql() const
  {
    if (!mysql_)
    {
      throw std::logic_error("getMysql() called but MySQL is not configured (no 'db' settings) for service '" +
                             serviceName_ + "'");
    }
    return *mysql_;
  }

  PostgresClient& getPostgres()
  {
    if (!postgres_)
    {
      throw std::logic_error("getPostgres() called but PostgreSQL is not configured (no 'postgres' settings) for service '" +
                             serviceName_ + "'");
    }
    return *postgres_;
  }
  const PostgresClient& getPostgres() const
  {
    if (!postgres_)
    {
      throw std::logic_error("getPostgres() called but PostgreSQL is not configured (no 'postgres' settings) for service '" +
                             serviceName_ + "'");
    }
    return *postgres_;
  }

  RmqClient& getRmqClient()
  {
    if (!rabbitmq_)
    {
      throw std::logic_error("getRmqClient() called but RabbitMQ is not configured (no 'rabbitmq' settings) for "
                             "service '" +
                             serviceName_ + "'");
    }
    return *rabbitmq_;
  }
  const RmqClient& getRmqClient() const
  {
    if (!rabbitmq_)
    {
      throw std::logic_error("getRmqClient() called but RabbitMQ is not configured (no 'rabbitmq' settings) for "
                             "service '" +
                             serviceName_ + "'");
    }
    return *rabbitmq_;
  }

  WsServer& getWsServer()
  {
    if (!wsServer_)
    {
      throw std::logic_error("getWsServer() called but the WebSocket server is not configured (no 'websocket' "
                             "settings) for service '" +
                             serviceName_ + "'");
    }
    return *wsServer_;
  }
  const WsServer& getWsServer() const
  {
    if (!wsServer_)
    {
      throw std::logic_error("getWsServer() called but the WebSocket server is not configured (no 'websocket' "
                             "settings) for service '" +
                             serviceName_ + "'");
    }
    return *wsServer_;
  }

  TgBotClient& getTgBot()
  {
    if (!tgBot_)
    {
      throw std::logic_error("getTgBot() called but the Telegram bot is not configured (no 'tgbot' settings) for "
                             "service '" +
                             serviceName_ + "'");
    }
    return *tgBot_;
  }
  const TgBotClient& getTgBot() const
  {
    if (!tgBot_)
    {
      throw std::logic_error("getTgBot() called but the Telegram bot is not configured (no 'tgbot' settings) for "
                             "service '" +
                             serviceName_ + "'");
    }
    return *tgBot_;
  }

  ChronScheduler& getChronScheduler()
  {
    return chronScheduler_;
  }
  const ChronScheduler& getChronScheduler() const
  {
    return chronScheduler_;
  }

protected:
  /**
   * @brief Service-specific initialization hook
   *
   * Called after lifecycle initialization (logger, crash handler, signals).
   * Override this to perform service-specific setup.
   *
   * @return true if initialization successful, false otherwise
   */
  virtual bool onInit() = 0;

  /**
   * @brief Service-specific shutdown hook
   *
   * Called when shutdown is requested (signal or explicit call).
   * Override this to perform service-specific cleanup.
   */
  virtual void onShutdown() = 0;

  // Route-registration hooks, implemented by the generated service for each
  // subsystem it declares (HTTP/RMQ/WS/chron). start() invokes each one only
  // when that subsystem's settings are present (chron is always registered);
  // the no-op defaults mean a service without a given subsystem needs no
  // override.
  virtual void setupHttpRoutes() {}
  virtual void setupRmqRoutes() {}
  virtual void setupWsRoutes() {}
  virtual void setupTgBotRoutes() {}
  virtual void setupChronRoutes() {}

  // Log every configured subsystem (and which ones are disabled) at startup.
  void logSettings() const;

  BaseSettings::CPtr baseSettings_;
  HttpSettings::CPtr httpSettings_;
  RedisSettings::CPtr redisSettings_;
  DbSettings::CPtr dbSettings_;
  RmqSettings::CPtr rabbitMQSettings_;
  WsSettings::CPtr wsSettings_;
  TgBotSettings::CPtr tgBotSettings_;
  DbSettings::CPtr postgresSettings_;
  Logger logger_;
  ServiceLifecycle lifecycle_;
  std::string serviceName_;
  bool shutdownCalled_ = false;
  std::unique_ptr<HttpServiceBase> httpServer_;
#ifdef BOXPP_WITH_REDIS
  std::unique_ptr<RedisClient> redis_;
#endif
  std::unique_ptr<MysqlClient> mysql_;
  std::unique_ptr<PostgresClient> postgres_;
  std::unique_ptr<RmqClient> rabbitmq_;
  std::unique_ptr<WsServer> wsServer_;
  std::unique_ptr<TgBotClient> tgBot_;
  ChronScheduler chronScheduler_;
  std::thread rabbitmqEventThread_;
};

} // namespace boxpp
