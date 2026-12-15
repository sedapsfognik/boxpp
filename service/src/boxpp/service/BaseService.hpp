#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <boxpp/service/DeclaredResources.hpp>
#include <boxpp/service/Logger.hpp>
#include <boxpp/service/NamedResources.hpp>
#include <boxpp/service/ServiceLifecycle.hpp>
#include <boxpp/service/chron/ChronScheduler.hpp>
#include <settings/BaseSettings.hpp>
#include <settings/ClientSettings.hpp>
#include <settings/DbSettings.hpp>
#include <settings/HttpSettings.hpp>
#include <settings/RedisSettings.hpp>
#include <settings/RmqSettings.hpp>
#include <settings/Settings.hpp>
#include <settings/TgBotSettings.hpp>
#include <settings/WsSettings.hpp>

#include <string_view>

// The resources are only named here: BaseService owns them through pointers
// (NamedResources.hpp), so a file that includes this header does not compile Pistache,
// sqlpp11, redis++, AMQP-CPP or Beast. Code that uses a resource includes its
// header: <boxpp/service/databases/PostgresClient.hpp>, <boxpp/service/rmq/RmqClient.hpp>, …
class HttpServiceBase;

namespace boxpp
{
class MysqlClient;
class PostgresClient;
class RedisClient;
class RmqClient;
class WsServer;
class TgBotClient;
class HttpTransport;

/**
 * @brief Abstract base class for all services
 *
 * Integrates ServiceLifecycle, Logger and the service's named resources (see
 * DeclaredResources.hpp): HTTP servers, MySQL and PostgreSQL databases, Redis
 * instances, RabbitMQ connections, WebSocket servers, Telegram bots and the settings
 * of the services it calls (`clients`), with the one HTTP transport their clients share.
 * The generated base (<Name>Base) passes the settings its validate() checked against
 * the names its spec declares (settingsProblems()); start() creates every resource,
 * calls onInit(), registers the routes and serves until shutdown.
 *
 * The class a service writes (`class <Name> final : public <Name>Base`, the one
 * entry point to its business logic):
 * 1. Overrides onInit() for service-specific initialization
 * 2. Overrides onShutdown() for service-specific cleanup
 * 3. Is what main() constructs and calls start() on
 * 4. Uses spdlog:: functions for logging (logger is registered as default)
 */
class BaseService
{
public:
  /// `settings` match `declared` (settingsProblems() found none: the generated base's validate()
  /// checked them before the service was built). Each resource's settings are known from here on;
  /// the resources themselves exist once start() created them.
  BaseService(Settings::CPtr settings, DeclaredResources declared) noexcept;

  virtual ~BaseService() noexcept;

  /// What keeps `settings` from running a service that declares `declared`: per kind, a declared
  /// name with no entry, an entry that isn't declared, a name configured twice. Empty when they
  /// match. The generated base's validate() calls it before the service is built.
  static std::vector<std::string> settingsProblems(const Settings& settings, const DeclaredResources& declared) noexcept;

  /**
   * @brief Start the service
   *
   * Initializes the lifecycle (crash handler, signals), connects every resource,
   * calls onInit(), then registers the routes and serves until a shutdown signal.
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

  const Settings::CPtr& getSettings() const noexcept;

  const BaseSettings& getBaseSettings() const noexcept;

  const DeclaredResources& getDeclaredResources() const noexcept;

  Logger& getLogger() noexcept;

  const Logger& getLogger() const noexcept;

  // -------------------------------------------------------------------------
  // Named resources. `name` is one the service spec declares in `resources:`;
  // the generated service also has a typed accessor per name (e.g.
  // notesPostgres() for getPostgres("notes")). An unknown name is a
  // programming error: boxpp::fatal aborts.
  // -------------------------------------------------------------------------

  HttpServiceBase& getHttpServer(std::string_view name) const noexcept;

  HttpSettings::CPtr getHttpSettings(std::string_view name) const noexcept;

  MysqlClient& getMysql(std::string_view name) const noexcept;

  DbSettings::CPtr getMysqlSettings(std::string_view name) const noexcept;

  PostgresClient& getPostgres(std::string_view name) const noexcept;

  DbSettings::CPtr getPostgresSettings(std::string_view name) const noexcept;

  RedisClient& getRedis(std::string_view name) const noexcept;

  RedisSettings::CPtr getRedisSettings(std::string_view name) const noexcept;

  RmqClient& getRmq(std::string_view name) const noexcept;

  RmqSettings::CPtr getRmqSettings(std::string_view name) const noexcept;

  WsServer& getWsServer(std::string_view name) const noexcept;

  WsSettings::CPtr getWsSettings(std::string_view name) const noexcept;

  TgBotClient& getTgBot(std::string_view name) const noexcept;

  TgBotSettings::CPtr getTgBotSettings(std::string_view name) const noexcept;

  /// The settings of a service it calls (`resources.clients`); the generated base builds its client.
  ClientSettings::CPtr getClientSettings(std::string_view name) const noexcept;

  /// The one HTTP transport (boxpp::CurlTransport: kept-alive connections) every client of the
  /// service shares: the generated base's clients, and any the service builds itself (a provider's
  /// API behind a signing transport).
  const std::shared_ptr<HttpTransport>& clientTransport() const noexcept;

  ChronScheduler& getChronScheduler() noexcept;

  const ChronScheduler& getChronScheduler() const noexcept;

protected:
  /**
   * @brief Service-specific initialization hook
   *
   * Called in start() when every connection is up (the databases, Redis, RabbitMQ; the servers
   * and bots created) and before anything serves: no request, message, command or job reaches the
   * service before it returns true. False stops the service.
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
  virtual void setupHttpRoutes() noexcept;

  virtual void setupRmqRoutes() noexcept;

  virtual void setupWsRoutes() noexcept;

  virtual void setupTgBotRoutes() noexcept;

  virtual void setupChronRoutes() noexcept;

  // Log every configured resource at startup (passwords and tokens left out).
  void logSettings() const noexcept;

private:
  // start()'s first half: connects the databases, Redis and RabbitMQ, creates the WebSocket and
  // HTTP servers and the bots without serving, registers the chron jobs. False (logged) on a failure.
  bool connect() noexcept;
  // start()'s second half, after onInit(): binds every transport's routes and starts serving (the
  // RabbitMQ loops, the WebSocket servers, the bots' long-polls, the HTTP servers). False (logged)
  // on a failure.
  bool serve() noexcept;

  // Fills the registries with each resource's name and settings (the constructor).
  void collectResources() noexcept;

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
  // Only the settings: the generated base builds each client (its type is the protocol's), so an
  // entry's resource stays empty.
  NamedResources<HttpTransport, ClientSettings> clients_;
  std::shared_ptr<HttpTransport> clientTransport_;
  ChronScheduler chronScheduler_;
};

} // namespace boxpp
