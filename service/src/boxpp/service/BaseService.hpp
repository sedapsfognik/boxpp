#pragma once

#include <memory>
#include <string>
#include <vector>

#include <boxpp/service/Logger.hpp>
#include <boxpp/service/Resources.hpp>
#include <boxpp/service/ServiceLifecycle.hpp>
#include <boxpp/service/chron/ChronScheduler.hpp>
#include <settings/BaseSettings.hpp>
#include <settings/DbSettings.hpp>
#include <settings/HttpSettings.hpp>
#include <settings/RedisSettings.hpp>
#include <settings/RmqSettings.hpp>
#include <settings/Settings.hpp>
#include <settings/TgBotSettings.hpp>
#include <settings/WsSettings.hpp>

#include <string_view>

// The resources are only named here: BaseService owns them through pointers
// (Resources.hpp), so a file that includes this header does not compile Pistache,
// sqlpp11, redis++, AMQP-CPP or Beast. Code that uses a resource includes its
// header: <boxpp/service/PostgresClient.hpp>, <boxpp/service/RmqClient.hpp>, …
class HttpServiceBase;

namespace boxpp
{
class MysqlClient;
class PostgresClient;
class RedisClient;
class RmqClient;
class WsServer;
class TgBotClient;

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
  BaseService(Settings::CPtr settings, DeclaredResources declared) noexcept;

  virtual ~BaseService() noexcept;

  /**
   * @brief Start the service
   *
   * Checks the settings against the declared resources, initializes the
   * lifecycle (crash handler, signals), creates every resource, registers the
   * routes, calls onInit() and serves until a shutdown signal.
   *
   * @return true after a clean shutdown, false if the service could not start
   */
  bool start() noexcept;

  /**
   * @brief Stop the service
   *
   * Calls onShutdown() if not already called, then stops every resource.
   */
  void stop() noexcept;

  bool isShutdownRequested() const noexcept;

  const std::string& getServiceName() const noexcept;

  const Settings::CPtr& getSettings() const noexcept
  {
    return settings_;
  }

  const BaseSettings& getBaseSettings() const noexcept
  {
    return settings_->base();
  }

  const DeclaredResources& getDeclaredResources() const noexcept
  {
    return declared_;
  }

  Logger& getLogger() noexcept
  {
    return logger_;
  }

  const Logger& getLogger() const noexcept
  {
    return logger_;
  }

  // -------------------------------------------------------------------------
  // Named resources. `name` is one the service spec declares in `resources:`;
  // the generated service also has a typed accessor per name (e.g.
  // notesPostgres() for getPostgres("notes")). An unknown name is a
  // programming error: boxpp::fatal aborts.
  // -------------------------------------------------------------------------

  HttpServiceBase& getHttpServer(std::string_view name) const noexcept
  {
    return http_.get(name, serviceName_);
  }

  HttpSettings::CPtr getHttpSettings(std::string_view name) const noexcept
  {
    return http_.settings(name, serviceName_);
  }

  MysqlClient& getMysql(std::string_view name) const noexcept
  {
    return mysql_.get(name, serviceName_);
  }

  DbSettings::CPtr getMysqlSettings(std::string_view name) const noexcept
  {
    return mysql_.settings(name, serviceName_);
  }

  PostgresClient& getPostgres(std::string_view name) const noexcept
  {
    return postgres_.get(name, serviceName_);
  }

  DbSettings::CPtr getPostgresSettings(std::string_view name) const noexcept
  {
    return postgres_.settings(name, serviceName_);
  }

  RedisClient& getRedis(std::string_view name) const noexcept
  {
    return redis_.get(name, serviceName_);
  }

  RedisSettings::CPtr getRedisSettings(std::string_view name) const noexcept
  {
    return redis_.settings(name, serviceName_);
  }

  RmqClient& getRmq(std::string_view name) const noexcept
  {
    return rabbitmq_.get(name, serviceName_);
  }

  RmqSettings::CPtr getRmqSettings(std::string_view name) const noexcept
  {
    return rabbitmq_.settings(name, serviceName_);
  }

  WsServer& getWsServer(std::string_view name) const noexcept
  {
    return websocket_.get(name, serviceName_);
  }

  WsSettings::CPtr getWsSettings(std::string_view name) const noexcept
  {
    return websocket_.settings(name, serviceName_);
  }

  TgBotClient& getTgBot(std::string_view name) const noexcept
  {
    return tgbot_.get(name, serviceName_);
  }

  TgBotSettings::CPtr getTgBotSettings(std::string_view name) const noexcept
  {
    return tgbot_.settings(name, serviceName_);
  }

  ChronScheduler& getChronScheduler() noexcept
  {
    return chronScheduler_;
  }

  const ChronScheduler& getChronScheduler() const noexcept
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
  virtual bool onInit() noexcept = 0;

  /**
   * @brief Service-specific shutdown hook
   *
   * Called first in stop(), while every resource is still alive.
   */
  virtual void onShutdown() noexcept = 0;

  // Route-registration hooks, implemented by the generated service: each binds
  // every endpoint of its kind to the resource the endpoint names (`server:`,
  // `connection:`, `bot:` in the spec). start() calls each once, after the
  // kind's resources are created and before they start serving.
  virtual void setupHttpRoutes() noexcept
  {
  }

  virtual void setupRmqRoutes() noexcept
  {
  }

  virtual void setupWsRoutes() noexcept
  {
  }

  virtual void setupTgBotRoutes() noexcept
  {
  }

  virtual void setupChronRoutes() noexcept
  {
  }

  // Log every configured resource at startup (passwords and tokens left out).
  void logSettings() const noexcept;

private:
  // Checks the settings against declared_ and fills the registries with each
  // resource's name and settings; false (errors logged) on any mismatch.
  bool collectResources() noexcept;

  Settings::CPtr settings_;
  DeclaredResources declared_;
  Logger logger_;
  ServiceLifecycle lifecycle_;
  std::string serviceName_;
  bool shutdownCalled_ = false;

  // Initialised in BaseService.cpp, where the resource types are complete.
  NamedResources<HttpServiceBase, HttpSettings> http_;
  NamedResources<MysqlClient, DbSettings> mysql_;
  NamedResources<PostgresClient, DbSettings> postgres_;
  NamedResources<RedisClient, RedisSettings> redis_;
  NamedResources<RmqClient, RmqSettings> rabbitmq_;
  NamedResources<WsServer, WsSettings> websocket_;
  NamedResources<TgBotClient, TgBotSettings> tgbot_;
  ChronScheduler chronScheduler_;
};

} // namespace boxpp
