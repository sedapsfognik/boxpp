#pragma once

#include <boxpp/service/Logger.hpp>
#include <boxpp/service/MysqlClient.hpp>
#include <boxpp/service/PostgresClient.hpp>
#include <boxpp/service/Resources.hpp>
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
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include <settings/BaseSettings.hpp>
#include <settings/DbSettings.hpp>
#include <settings/HttpSettings.hpp>
#include <settings/RmqSettings.hpp>
#include <settings/RedisSettings.hpp>
#include <settings/Settings.hpp>
#include <settings/TgBotSettings.hpp>
#include <settings/WsSettings.hpp>

namespace boxpp
{

/**
 * @brief Abstract base class for all services
 *
 * Integrates ServiceLifecycle, Logger and the service's named resources (see
 * Resources.hpp): HTTP servers, MySQL and PostgreSQL databases, Redis
 * instances, RabbitMQ connections, WebSocket servers and Telegram bots. The
 * generated service passes the names its spec declares; start() checks them
 * against the settings, creates every resource, registers the routes, calls
 * onInit() and serves until shutdown.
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
  BaseService(Settings::CPtr settings, DeclaredResources declared)
    : settings_(std::move(settings))
    , declared_(std::move(declared))
    , logger_(settings_->base()->logs_folder(), settings_->base()->service_name())
    , lifecycle_(settings_->base()->crash_dumps_folder())
    , serviceName_(settings_->base()->service_name())
  {
  }

  virtual ~BaseService();

  /**
   * @brief Start the service
   *
   * Checks the settings against the declared resources, initializes the
   * lifecycle (crash handler, signals), creates every resource, registers the
   * routes, calls onInit() and serves until a shutdown signal.
   *
   * @return true after a clean shutdown, false if the service could not start
   */
  bool start();

  /**
   * @brief Stop the service
   *
   * Calls onShutdown() if not already called, then stops every resource.
   */
  void stop();

  bool isShutdownRequested() const;

  const std::string& getServiceName() const;

  const Settings::CPtr& getSettings() const
  {
    return settings_;
  }

  BaseSettings::CPtr getBaseSettings() const
  {
    return settings_->base();
  }

  const DeclaredResources& getDeclaredResources() const
  {
    return declared_;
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
  // Named resources. `name` is one the service spec declares in `resources:`;
  // the generated service also has a typed accessor per name (e.g.
  // notesPostgres() for getPostgres("notes")). An unknown name throws
  // std::logic_error.
  // -------------------------------------------------------------------------

  HttpServiceBase& getHttpServer(std::string_view name) const
  {
    return http_.get(name, serviceName_);
  }
  HttpSettings::CPtr getHttpSettings(std::string_view name) const
  {
    return http_.settings(name, serviceName_);
  }

  MysqlClient& getMysql(std::string_view name) const
  {
    return mysql_.get(name, serviceName_);
  }
  DbSettings::CPtr getMysqlSettings(std::string_view name) const
  {
    return mysql_.settings(name, serviceName_);
  }

  PostgresClient& getPostgres(std::string_view name) const
  {
    return postgres_.get(name, serviceName_);
  }
  DbSettings::CPtr getPostgresSettings(std::string_view name) const
  {
    return postgres_.settings(name, serviceName_);
  }

#ifdef BOXPP_WITH_REDIS
  RedisClient& getRedis(std::string_view name) const
  {
    return redis_.get(name, serviceName_);
  }
#endif

  RmqClient& getRmq(std::string_view name) const
  {
    return rabbitmq_.get(name, serviceName_);
  }
  RmqSettings::CPtr getRmqSettings(std::string_view name) const
  {
    return rabbitmq_.settings(name, serviceName_);
  }

  WsServer& getWsServer(std::string_view name) const
  {
    return websocket_.get(name, serviceName_);
  }
  WsSettings::CPtr getWsSettings(std::string_view name) const
  {
    return websocket_.settings(name, serviceName_);
  }

  TgBotClient& getTgBot(std::string_view name) const
  {
    return tgbot_.get(name, serviceName_);
  }
  TgBotSettings::CPtr getTgBotSettings(std::string_view name) const
  {
    return tgbot_.settings(name, serviceName_);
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
   * Called last in start(), when every resource is created and running.
   *
   * @return true if initialization successful, false otherwise
   */
  virtual bool onInit() = 0;

  /**
   * @brief Service-specific shutdown hook
   *
   * Called first in stop(), while every resource is still alive.
   */
  virtual void onShutdown() = 0;

  // Route-registration hooks, implemented by the generated service: each binds
  // every endpoint of its kind to the resource the endpoint names (`server:`,
  // `connection:`, `bot:` in the spec). start() calls each once, after the
  // kind's resources are created and before they start serving.
  virtual void setupHttpRoutes() {}
  virtual void setupRmqRoutes() {}
  virtual void setupWsRoutes() {}
  virtual void setupTgBotRoutes() {}
  virtual void setupChronRoutes() {}

  // Log every configured resource at startup (passwords and tokens left out).
  void logSettings() const;

private:
  // Checks the settings against declared_ and fills the registries with each
  // resource's name and settings; false (errors logged) on any mismatch.
  bool collectResources();

  Settings::CPtr settings_;
  DeclaredResources declared_;
  Logger logger_;
  ServiceLifecycle lifecycle_;
  std::string serviceName_;
  bool shutdownCalled_ = false;

  NamedResources<HttpServiceBase, HttpSettings> http_{ "http" };
  NamedResources<MysqlClient, DbSettings> mysql_{ "mysql" };
  NamedResources<PostgresClient, DbSettings> postgres_{ "postgres" };
#ifdef BOXPP_WITH_REDIS
  NamedResources<RedisClient, RedisSettings> redis_{ "redis" };
#endif
  NamedResources<RmqClient, RmqSettings> rabbitmq_{ "rabbitmq" };
  NamedResources<WsServer, WsSettings> websocket_{ "websocket" };
  NamedResources<TgBotClient, TgBotSettings> tgbot_{ "tgbot" };
  ChronScheduler chronScheduler_;
  std::vector<std::thread> rabbitmqEventThreads_;
};

} // namespace boxpp
