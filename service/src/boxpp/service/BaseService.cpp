#include <chrono>
#include <optional>
#include <thread>

#include <boxpp/client/CurlTransport.hpp>
#include <boxpp/service/BaseService.hpp>
#include <boxpp/service/ResourceNames.hpp>
#include <boxpp/service/databases/MysqlClient.hpp>
#include <boxpp/service/databases/PostgresClient.hpp>
#include <boxpp/service/databases/RedisClient.hpp>
#include <boxpp/service/http/HttpServiceBase.hpp>
#include <boxpp/service/rmq/RmqClient.hpp>
#include <boxpp/service/telegram/TgBotClient.hpp>
#include <boxpp/service/ws/WsServer.hpp>
#include <spdlog/spdlog.h>

namespace boxpp
{

namespace
{

/// The names of a kind's settings entries.
template<typename ResourceSettings>
std::vector<std::string> configuredNames(const std::optional<std::vector<ResourceSettings>>& entries) noexcept
{
  std::vector<std::string> names;
  if (entries)
  {
    for (const ResourceSettings& entry : *entries)
    {
      names.push_back(entry.name());
    }
  }
  return names;
}

// Each entry's settings as a CPtr that shares ownership with the whole
// Settings object (aliasing constructor): no copies, and it lives as long as
// the service does.
template<typename Resource, typename ResourceSettings>
void addEntries(NamedResources<Resource, ResourceSettings>& resources,
                const Settings::CPtr& owner,
                const std::optional<std::vector<ResourceSettings>>& entries) noexcept
{
  if (entries)
  {
    for (const ResourceSettings& entry : *entries)
    {
      resources.add(entry.name(), std::shared_ptr<const ResourceSettings>(owner, &entry));
    }
  }
}

} // namespace

// Every resource stops its own threads when destroyed, also when start()
// failed half-way and stop() never ran.
BaseService::BaseService(Settings::CPtr settings, DeclaredResources declared) noexcept
  : settings_(std::move(settings))
  , declared_(std::move(declared))
  , logger_(settings_->base().logs_folder(), settings_->base().service_name())
  , lifecycle_(settings_->base().crash_dumps_folder())
  , serviceName_(settings_->base().service_name())
  , http_("http")
  , mysql_("mysql")
  , postgres_("postgres")
  , redis_("redis")
  , rabbitmq_("rabbitmq")
  , websocket_("websocket")
  , tgbot_("tgbot")
  , clients_("clients")
  , clientTransport_(std::make_shared<CurlTransport>())
{
  collectResources();
}

std::vector<std::string> BaseService::settingsProblems(const Settings& settings, const DeclaredResources& declared) noexcept
{
  std::vector<std::string> problems;
  const auto check = [&problems](const std::string& kind, const std::vector<std::string>& declaredNames, const std::vector<std::string>& configured)
  {
    for (std::string& problem : checkResourceNames(kind, declaredNames, configured))
    {
      problems.push_back(std::move(problem));
    }
  };
  check("http", declared.http, configuredNames(settings.http()));
  check("mysql", declared.mysql, configuredNames(settings.mysql()));
  check("postgres", declared.postgres, configuredNames(settings.postgres()));
  check("redis", declared.redis, configuredNames(settings.redis()));
  check("rabbitmq", declared.rabbitmq, configuredNames(settings.rabbitmq()));
  check("websocket", declared.websocket, configuredNames(settings.websocket()));
  check("tgbot", declared.tgbot, configuredNames(settings.tgbot()));
  check("clients", declared.clients, configuredNames(settings.clients()));
  return problems;
}

void BaseService::collectResources() noexcept
{
  addEntries(http_, settings_, settings_->http());
  addEntries(mysql_, settings_, settings_->mysql());
  addEntries(postgres_, settings_, settings_->postgres());
  addEntries(redis_, settings_, settings_->redis());
  addEntries(rabbitmq_, settings_, settings_->rabbitmq());
  addEntries(websocket_, settings_, settings_->websocket());
  addEntries(tgbot_, settings_, settings_->tgbot());
  addEntries(clients_, settings_, settings_->clients());
}

void BaseService::logSettings() const noexcept
{
  const BaseSettings& base = settings_->base();
  spdlog::info("Settings loaded successfully:");
  spdlog::info("  Service Name: {}", base.service_name());
  spdlog::info("  Crash Dumps:  {}", base.crash_dumps_folder());
  spdlog::info("  Logs Folder:  {}", base.logs_folder());
  spdlog::info("  Chron Jobs:   {}", base.chron_enabled().value_or(true) ? "run here" : "disabled here");

  for (const auto& entry : http_)
  {
    spdlog::info("  http      '{}': port={} threads={} jwt_ttl={}s",
                 entry.name,
                 entry.settings->service_port(),
                 entry.settings->threads_count(),
                 entry.settings->jwt_ttl());
  }
  for (const auto& entry : mysql_)
  {
    spdlog::info("  mysql     '{}': {}:{} database={} user={} pool={}",
                 entry.name,
                 entry.settings->host(),
                 entry.settings->port(),
                 entry.settings->database(),
                 entry.settings->user(),
                 entry.settings->pool_size());
  }
  for (const auto& entry : postgres_)
  {
    spdlog::info("  postgres  '{}': {}:{} database={} user={} pool={}",
                 entry.name,
                 entry.settings->host(),
                 entry.settings->port(),
                 entry.settings->database(),
                 entry.settings->user(),
                 entry.settings->pool_size());
  }
  for (const auto& entry : redis_)
  {
    spdlog::info(
      "  redis     '{}': {}:{} db={} pool={}", entry.name, entry.settings->host(), entry.settings->port(), entry.settings->db(), entry.settings->pool_size());
  }
  for (const auto& entry : rabbitmq_)
  {
    spdlog::info("  rabbitmq  '{}': {}:{} vhost={}", entry.name, entry.settings->host(), entry.settings->port(), entry.settings->vhost());
  }
  for (const auto& entry : websocket_)
  {
    spdlog::info("  websocket '{}': {}:{} threads={}", entry.name, entry.settings->host(), entry.settings->port(), entry.settings->threads_count());
  }
  for (const auto& entry : tgbot_)
  {
    spdlog::info("  tgbot     '{}': polling_timeout={}s", entry.name, entry.settings->polling_timeout());
  }
  for (const auto& entry : clients_)
  {
    spdlog::info("  client    '{}': {} timeout={}ms", entry.name, entry.settings->base_url(), entry.settings->timeout().count());
  }
}

bool BaseService::start() noexcept
{
  // Logger is already initialised in the constructor.
  // Initialise lifecycle (crash handler, signals). A shutdown signal sets a
  // flag that the run loop below polls; the actual teardown — including
  // onShutdown() — runs once on the main thread in stop() after the loop exits.
  if (!lifecycle_.initialize())
  {
    return false;
  }

  // The settings were checked before the service was built (the generated base's validate()):
  // every declared resource and client is configured, nothing else is, and the `service` section is
  // the spec's settings model.
  logSettings();

  // Every connection comes up first, so that onInit() may use any of them; nothing serves until
  // onInit() said the service can run: a request, a message or a job never reaches a service whose
  // checks failed (or haven't run yet). Stores first, then the transports' connections.
  if (!connect())
  {
    return false;
  }

  // Service-specific checks (user hook), with every connection up and nothing served yet.
  spdlog::info("Calling onInit() for service initialization");
  if (!onInit())
  {
    spdlog::error("Service initialization failed");
    return false;
  }

  // Now the transports serve: their routes are bound and each starts taking requests, messages,
  // commands; then the chron scheduler runs its jobs (`runOnStart` included).
  if (!serve())
  {
    return false;
  }

  if (settings_->base().chron_enabled().value_or(true))
  {
    chronScheduler_.start();
  }
  else
  {
    spdlog::info("[chron] disabled on this instance (base.chron_enabled = false): no job runs here");
  }

  spdlog::info("Service '{}' started successfully", serviceName_);

  // Run until a shutdown signal is received. Every resource runs on its own
  // background threads until then.
  while (!isShutdownRequested())
  {
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
  }

  stop();
  return true;
}

bool BaseService::connect() noexcept
{
  for (auto& entry : mysql_)
  {
    entry.resource = std::make_unique<MysqlClient>(entry.settings);
    if (!entry.resource->connect())
    {
      spdlog::error("Failed to connect to MySQL '{}'", entry.name);
      return false;
    }
  }

  for (auto& entry : postgres_)
  {
    entry.resource = std::make_unique<PostgresClient>(entry.settings);
    if (!entry.resource->connect())
    {
      spdlog::error("Failed to connect to PostgreSQL '{}'", entry.name);
      return false;
    }
  }

  for (auto& entry : redis_)
  {
    entry.resource = std::make_unique<RedisClient>(entry.settings);
    if (!entry.resource->connect())
    {
      spdlog::error("Failed to connect to Redis '{}'", entry.name);
      return false;
    }
  }

  // RabbitMQ: connected, its event loop not running yet (what onInit() publishes waits for it).
  for (auto& entry : rabbitmq_)
  {
    entry.resource = std::make_unique<RmqClient>(entry.settings);
    if (!entry.resource->connect())
    {
      spdlog::error("Failed to connect to RabbitMQ '{}'", entry.name);
      return false;
    }
  }

  // The servers and bots exist (their accessors work in onInit()) but don't serve yet.
  for (auto& entry : websocket_)
  {
    entry.resource = std::make_unique<WsServer>(entry.settings);
  }
  for (auto& entry : tgbot_)
  {
    entry.resource = std::make_unique<TgBotClient>(entry.settings);
  }
  for (auto& entry : http_)
  {
    entry.resource = std::make_unique<HttpServiceBase>();
  }

  // The chron jobs are registered now; the scheduler starts after serve().
  setupChronRoutes();
  return true;
}

bool BaseService::serve() noexcept
{
  // --- RabbitMQ: register the consumers, then run each connection's event loop (its own thread). ---
  if (!rabbitmq_.empty())
  {
    setupRmqRoutes();
    for (auto& entry : rabbitmq_)
    {
      if (!entry.resource->start())
      {
        spdlog::error("Failed to start RabbitMQ '{}'", entry.name);
        return false;
      }
    }
  }

  // --- WebSocket: register the handlers, start serving ---
  if (!websocket_.empty())
  {
    setupWsRoutes();
    for (auto& entry : websocket_)
    {
      entry.resource->start();
      spdlog::info("[ws] '{}' server started on port {}", entry.name, entry.settings->port());
    }
  }

  // --- Telegram bots: register the handlers, start long-polling ---
  if (!tgbot_.empty())
  {
    setupTgBotRoutes();
    for (auto& entry : tgbot_)
    {
      if (!entry.resource->start())
      {
        spdlog::error("Failed to start Telegram bot '{}'", entry.name);
        return false;
      }
    }
  }

  // --- HTTP: register the routes, bind and serve on background worker threads (non-blocking). ---
  if (!http_.empty())
  {
    setupHttpRoutes();
    for (auto& entry : http_)
    {
      if (!entry.resource->init(Pistache::Address(Pistache::Ipv4::any(), Pistache::Port(entry.settings->service_port())), entry.settings->threads_count()) ||
          !entry.resource->start())
      {
        spdlog::error("[http] '{}' could not serve on port {}", entry.name, entry.settings->service_port());
        return false;
      }
      spdlog::info("[http] '{}' listening on port {}", entry.name, entry.settings->service_port());
    }
  }
  return true;
}

void BaseService::stop() noexcept
{
  if (shutdownCalled_)
  {
    return;
  }
  shutdownCalled_ = true;

  spdlog::info("Stopping service '{}'", serviceName_);

  // User cleanup first, while every resource is still alive.
  onShutdown();

  // Stop the Telegram long-polls first so no new commands arrive mid-teardown.
  for (auto& entry : tgbot_)
  {
    if (entry.resource)
    {
      entry.resource->stop();
    }
  }

  // Stop every RabbitMQ connection: its event loop, then the connection.
  for (auto& entry : rabbitmq_)
  {
    if (entry.resource)
    {
      entry.resource->disconnect();
    }
  }

  for (auto& entry : websocket_)
  {
    if (entry.resource)
    {
      entry.resource->stop();
    }
  }

  for (auto& entry : http_)
  {
    if (entry.resource)
    {
      entry.resource->shutdown();
    }
  }

  // Stop the chron scheduler (joins its worker thread).
  chronScheduler_.stop();

  // Disconnect the stores last: handlers that were still running could use them.
  for (auto& entry : redis_)
  {
    if (entry.resource)
    {
      entry.resource->disconnect();
    }
  }
  for (auto& entry : mysql_)
  {
    if (entry.resource)
    {
      entry.resource->disconnect();
    }
  }
  for (auto& entry : postgres_)
  {
    if (entry.resource)
    {
      entry.resource->disconnect();
    }
  }

  lifecycle_.cleanup();
  spdlog::info("Service '{}' stopped", serviceName_);
}

bool BaseService::isShutdownRequested() const noexcept
{
  return lifecycle_.isShutdownRequested();
}

const std::string& BaseService::getServiceName() const noexcept
{
  return serviceName_;
}

const Settings::CPtr& BaseService::getSettings() const noexcept
{
  return settings_;
}

const BaseSettings& BaseService::getBaseSettings() const noexcept
{
  return settings_->base();
}

const DeclaredResources& BaseService::getDeclaredResources() const noexcept
{
  return declared_;
}

Logger& BaseService::getLogger() noexcept
{
  return logger_;
}

const Logger& BaseService::getLogger() const noexcept
{
  return logger_;
}

HttpServiceBase& BaseService::getHttpServer(const std::string_view name) const noexcept
{
  return http_.get(name, serviceName_);
}

HttpSettings::CPtr BaseService::getHttpSettings(const std::string_view name) const noexcept
{
  return http_.settings(name, serviceName_);
}

MysqlClient& BaseService::getMysql(const std::string_view name) const noexcept
{
  return mysql_.get(name, serviceName_);
}

DbSettings::CPtr BaseService::getMysqlSettings(const std::string_view name) const noexcept
{
  return mysql_.settings(name, serviceName_);
}

PostgresClient& BaseService::getPostgres(const std::string_view name) const noexcept
{
  return postgres_.get(name, serviceName_);
}

DbSettings::CPtr BaseService::getPostgresSettings(const std::string_view name) const noexcept
{
  return postgres_.settings(name, serviceName_);
}

RedisClient& BaseService::getRedis(const std::string_view name) const noexcept
{
  return redis_.get(name, serviceName_);
}

RedisSettings::CPtr BaseService::getRedisSettings(const std::string_view name) const noexcept
{
  return redis_.settings(name, serviceName_);
}

RmqClient& BaseService::getRmq(const std::string_view name) const noexcept
{
  return rabbitmq_.get(name, serviceName_);
}

RmqSettings::CPtr BaseService::getRmqSettings(const std::string_view name) const noexcept
{
  return rabbitmq_.settings(name, serviceName_);
}

WsServer& BaseService::getWsServer(const std::string_view name) const noexcept
{
  return websocket_.get(name, serviceName_);
}

WsSettings::CPtr BaseService::getWsSettings(const std::string_view name) const noexcept
{
  return websocket_.settings(name, serviceName_);
}

TgBotClient& BaseService::getTgBot(const std::string_view name) const noexcept
{
  return tgbot_.get(name, serviceName_);
}

TgBotSettings::CPtr BaseService::getTgBotSettings(const std::string_view name) const noexcept
{
  return tgbot_.settings(name, serviceName_);
}

ClientSettings::CPtr BaseService::getClientSettings(const std::string_view name) const noexcept
{
  return clients_.settings(name, serviceName_);
}

const std::shared_ptr<HttpTransport>& BaseService::clientTransport() const noexcept
{
  return clientTransport_;
}

ChronScheduler& BaseService::getChronScheduler() noexcept
{
  return chronScheduler_;
}

const ChronScheduler& BaseService::getChronScheduler() const noexcept
{
  return chronScheduler_;
}

// A service without endpoints of a kind binds nothing: the generated service overrides the hooks of
// the kinds its spec has.

void BaseService::setupHttpRoutes() noexcept
{
}

void BaseService::setupRmqRoutes() noexcept
{
}

void BaseService::setupWsRoutes() noexcept
{
}

void BaseService::setupTgBotRoutes() noexcept
{
}

void BaseService::setupChronRoutes() noexcept
{
}

// Defined here, where the resource clients the header only declares are complete.
BaseService::~BaseService() noexcept = default;

} // namespace boxpp
