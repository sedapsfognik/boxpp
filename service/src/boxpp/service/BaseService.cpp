#include <chrono>
#include <optional>
#include <thread>

#include <boxpp/service/BaseService.hpp>
#include <boxpp/service/databases/MysqlClient.hpp>
#include <boxpp/service/databases/PostgresClient.hpp>
#include <boxpp/service/databases/RedisClient.hpp>
#include <boxpp/service/http/HttpService.hpp>
#include <boxpp/service/rmq/RmqClient.hpp>
#include <boxpp/service/telegram/TgBotClient.hpp>
#include <boxpp/service/ws/WsServer.hpp>
#include <spdlog/spdlog.h>

namespace boxpp
{

namespace
{

template<typename SettingsT>
std::vector<std::string> configuredNames(const std::optional<std::vector<SettingsT>>& entries) noexcept
{
  std::vector<std::string> names;
  if (entries)
  {
    for (const auto& e : *entries)
    {
      names.push_back(e.name());
    }
  }
  return names;
}

// Each entry's settings as a CPtr that shares ownership with the whole
// Settings object (aliasing constructor): no copies, and it lives as long as
// the service does.
template<typename SettingsT, typename Registry>
void addEntries(Registry& registry, const Settings::CPtr& owner, const std::optional<std::vector<SettingsT>>& entries) noexcept
{
  if (entries)
  {
    for (const auto& e : *entries)
    {
      registry.add(e.name(), std::shared_ptr<const SettingsT>(owner, &e));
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
{
}

BaseService::~BaseService() = default;

bool BaseService::collectResources() noexcept
{
  std::vector<std::string> errors;
  const auto check = [&errors](const std::string& kind, const std::vector<std::string>& declared, const std::vector<std::string>& configured)
  {
    for (auto& e : checkResourceNames(kind, declared, configured))
    {
      errors.push_back(std::move(e));
    }
  };
  check("http", declared_.http, configuredNames(settings_->http()));
  check("mysql", declared_.mysql, configuredNames(settings_->mysql()));
  check("postgres", declared_.postgres, configuredNames(settings_->postgres()));
  check("redis", declared_.redis, configuredNames(settings_->redis()));
  check("rabbitmq", declared_.rabbitmq, configuredNames(settings_->rabbitmq()));
  check("websocket", declared_.websocket, configuredNames(settings_->websocket()));
  check("tgbot", declared_.tgbot, configuredNames(settings_->tgbot()));
  if (!errors.empty())
  {
    spdlog::error("Service '{}' settings do not match its declared resources:", serviceName_);
    for (const auto& e : errors)
    {
      spdlog::error("  - {}", e);
    }
    return false;
  }

  addEntries(http_, settings_, settings_->http());
  addEntries(mysql_, settings_, settings_->mysql());
  addEntries(postgres_, settings_, settings_->postgres());
  addEntries(redis_, settings_, settings_->redis());
  addEntries(rabbitmq_, settings_, settings_->rabbitmq());
  addEntries(websocket_, settings_, settings_->websocket());
  addEntries(tgbot_, settings_, settings_->tgbot());
  return true;
}

void BaseService::logSettings() const noexcept
{
  const BaseSettings& base = settings_->base();
  spdlog::info("Settings loaded successfully:");
  spdlog::info("  Service Name: {}", base.service_name());
  spdlog::info("  Crash Dumps:  {}", base.crash_dumps_folder());
  spdlog::info("  Logs Folder:  {}", base.logs_folder());

  for (const auto& e : http_)
  {
    spdlog::info("  http      '{}': port={} threads={} jwt_ttl={}s", e.name, e.settings->service_port(), e.settings->threads_count(), e.settings->jwt_ttl());
  }
  for (const auto& e : mysql_)
  {
    spdlog::info("  mysql     '{}': {}:{} database={} user={} pool={}",
                 e.name,
                 e.settings->host(),
                 e.settings->port(),
                 e.settings->database(),
                 e.settings->user(),
                 e.settings->pool_size());
  }
  for (const auto& e : postgres_)
  {
    spdlog::info("  postgres  '{}': {}:{} database={} user={} pool={}",
                 e.name,
                 e.settings->host(),
                 e.settings->port(),
                 e.settings->database(),
                 e.settings->user(),
                 e.settings->pool_size());
  }
  for (const auto& e : redis_)
  {
    spdlog::info("  redis     '{}': {}:{} db={} pool={}", e.name, e.settings->host(), e.settings->port(), e.settings->db(), e.settings->pool_size());
  }
  for (const auto& e : rabbitmq_)
  {
    spdlog::info("  rabbitmq  '{}': {}:{} vhost={}", e.name, e.settings->host(), e.settings->port(), e.settings->vhost());
  }
  for (const auto& e : websocket_)
  {
    spdlog::info("  websocket '{}': {}:{} threads={}", e.name, e.settings->host(), e.settings->port(), e.settings->threads_count());
  }
  for (const auto& e : tgbot_)
  {
    spdlog::info("  tgbot     '{}': polling_timeout={}s", e.name, e.settings->polling_timeout());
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

  // Every declared resource must be configured, and nothing undeclared may be:
  // a missing or misspelled resource stops the service here, before anything
  // connects.
  if (!collectResources())
  {
    return false;
  }

  logSettings();

  // Every resource is brought up first so that onInit() (called last) may use
  // any of them. Stores first, then the transports that call handlers.

  for (auto& e : mysql_)
  {
    e.resource = std::make_unique<MysqlClient>(e.settings);
    if (!e.resource->connect())
    {
      spdlog::error("Failed to connect to MySQL '{}'", e.name);
      return false;
    }
  }

  for (auto& e : postgres_)
  {
    e.resource = std::make_unique<PostgresClient>(e.settings);
    if (!e.resource->connect())
    {
      spdlog::error("Failed to connect to PostgreSQL '{}'", e.name);
      return false;
    }
  }

  for (auto& e : redis_)
  {
    e.resource = std::make_unique<RedisClient>(e.settings);
    if (!e.resource->connect())
    {
      spdlog::error("Failed to connect to Redis '{}'", e.name);
      return false;
    }
  }

  // --- RabbitMQ: connect every connection, register consumers, then start each
  // connection's event loop (its own thread). ---
  for (auto& e : rabbitmq_)
  {
    e.resource = std::make_unique<RmqClient>(e.settings);
    if (!e.resource->connect())
    {
      spdlog::error("Failed to connect to RabbitMQ '{}'", e.name);
      return false;
    }
  }
  if (!rabbitmq_.empty())
  {
    setupRmqRoutes();
    for (auto& e : rabbitmq_)
    {
      if (!e.resource->start())
      {
        spdlog::error("Failed to start RabbitMQ '{}'", e.name);
        return false;
      }
    }
  }

  // --- WebSocket: create every server, register handlers, start serving ---
  for (auto& e : websocket_)
  {
    e.resource = std::make_unique<WsServer>(e.settings);
  }
  if (!websocket_.empty())
  {
    setupWsRoutes();
    for (auto& e : websocket_)
    {
      e.resource->start();
      spdlog::info("[ws] '{}' server started on port {}", e.name, e.settings->port());
    }
  }

  // --- Telegram bots: create, register handlers, start long-polling ---
  for (auto& e : tgbot_)
  {
    e.resource = std::make_unique<TgBotClient>(e.settings);
  }
  if (!tgbot_.empty())
  {
    setupTgBotRoutes();
    for (auto& e : tgbot_)
    {
      if (!e.resource->start())
      {
        spdlog::error("Failed to start Telegram bot '{}'", e.name);
        return false;
      }
    }
  }

  // --- Chron scheduler: always available; register the jobs now, start it
  // after onInit() (below), so a job — `runOnStart` included — sees what
  // onInit() prepared. ---
  setupChronRoutes();

  // --- HTTP: create every server, register routes, bind and serve on
  // background worker threads (non-blocking). ---
  for (auto& e : http_)
  {
    e.resource = std::make_unique<HttpServiceBase>();
  }
  if (!http_.empty())
  {
    setupHttpRoutes();
    for (auto& e : http_)
    {
      if (!e.resource->init(Pistache::Address(Pistache::Ipv4::any(), Pistache::Port(e.settings->service_port())), e.settings->threads_count()) ||
          !e.resource->start())
      {
        spdlog::error("[http] '{}' could not serve on port {}", e.name, e.settings->service_port());
        return false;
      }
      spdlog::info("[http] '{}' listening on port {}", e.name, e.settings->service_port());
    }
  }

  // Service-specific initialization (user hook), called LAST — every resource
  // is already created, wired and running.
  spdlog::info("Calling onInit() for service initialization");
  if (!onInit())
  {
    spdlog::error("Service initialization failed");
    return false;
  }

  chronScheduler_.start();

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
  for (auto& e : tgbot_)
  {
    if (e.resource)
    {
      e.resource->stop();
    }
  }

  // Stop every RabbitMQ connection: its event loop, then the connection.
  for (auto& e : rabbitmq_)
  {
    if (e.resource)
    {
      e.resource->disconnect();
    }
  }

  for (auto& e : websocket_)
  {
    if (e.resource)
    {
      e.resource->stop();
    }
  }

  for (auto& e : http_)
  {
    if (e.resource)
    {
      e.resource->shutdown();
    }
  }

  // Stop the chron scheduler (joins its worker thread).
  chronScheduler_.stop();

  // Disconnect the stores last: handlers that were still running could use them.
  for (auto& e : redis_)
  {
    if (e.resource)
    {
      e.resource->disconnect();
    }
  }
  for (auto& e : mysql_)
  {
    if (e.resource)
    {
      e.resource->disconnect();
    }
  }
  for (auto& e : postgres_)
  {
    if (e.resource)
    {
      e.resource->disconnect();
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

} // namespace boxpp
