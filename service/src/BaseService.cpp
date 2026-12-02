#include <boxpp/service/BaseService.hpp>
#include <boxpp/service/MysqlClient.hpp>
#include <boxpp/service/PostgresClient.hpp>
#include <boxpp/service/RmqClient.hpp>
#ifdef BOXPP_WITH_REDIS
#include <boxpp/service/RedisClient.hpp>
#endif
#include <boxpp/service/WsServer.hpp>
#include <boxpp/service/TgBotClient.hpp>

#include <chrono>
#include <thread>

#include <spdlog/spdlog.h>

namespace boxpp
{

BaseService::~BaseService() = default;

void BaseService::logSettings() const
{
  spdlog::info("Settings loaded successfully:");
  spdlog::info("  Service Name: {}", baseSettings_->service_name());
  spdlog::info("  Crash Dumps:  {}", baseSettings_->crash_dumps_folder());
  spdlog::info("  Logs Folder:  {}", baseSettings_->logs_folder());

  if (httpSettings_)
  {
    spdlog::info("  HTTP:      port={} threads={} jwt_ttl={}s",
                 httpSettings_->service_port(),
                 httpSettings_->threads_count(),
                 httpSettings_->jwt_ttl());
  }
  else
  {
    spdlog::info("  HTTP:      disabled (no 'http' settings)");
  }

  if (redisSettings_)
  {
    spdlog::info("  Redis:     {}:{} db={} pool={}",
                 redisSettings_->host(),
                 redisSettings_->port(),
                 redisSettings_->db(),
                 redisSettings_->pool_size());
  }
  else
  {
    spdlog::info("  Redis:     disabled (no 'redis' settings)");
  }

  if (dbSettings_)
  {
    spdlog::info("  MySQL:     {}:{} database={} user={}",
                 dbSettings_->host(),
                 dbSettings_->port(),
                 dbSettings_->database(),
                 dbSettings_->user());
  }
  else
  {
    spdlog::info("  MySQL:     disabled (no 'db' settings)");
  }

  if (postgresSettings_)
  {
    spdlog::info("  Postgres:  {}:{} database={} user={}",
                 postgresSettings_->host(),
                 postgresSettings_->port(),
                 postgresSettings_->database(),
                 postgresSettings_->user());
  }
  else
  {
    spdlog::info("  Postgres:  disabled (no 'postgres' settings)");
  }

  if (rabbitMQSettings_)
  {
    spdlog::info("  RabbitMQ:  {}:{} vhost={}",
                 rabbitMQSettings_->host(),
                 rabbitMQSettings_->port(),
                 rabbitMQSettings_->vhost());
  }
  else
  {
    spdlog::info("  RabbitMQ:  disabled (no 'rabbitmq' settings)");
  }

  if (wsSettings_)
  {
    spdlog::info("  WebSocket: {}:{} threads={}",
                 wsSettings_->host(),
                 wsSettings_->port(),
                 wsSettings_->threads_count());
  }
  else
  {
    spdlog::info("  WebSocket: disabled (no 'websocket' settings)");
  }

  if (tgBotSettings_)
  {
    spdlog::info("  Telegram:  enabled (polling_timeout={}s)", tgBotSettings_->polling_timeout());
  }
  else
  {
    spdlog::info("  Telegram:  disabled (no 'tgbot' settings)");
  }
}

bool BaseService::start()
{
  // Logger is already initialised in the constructor.
  // Initialise lifecycle (crash handler, signals). A shutdown signal sets a
  // flag that the run loop below polls; the actual teardown — including
  // onShutdown() — runs once on the main thread in stop() after the loop exits.
  if (!lifecycle_.initialize())
  {
    return false;
  }

  logSettings();

  // Each subsystem below is created, wired and started inside a single block
  // guarded by the presence of its settings section — no settings, no
  // subsystem. Every configured subsystem is brought up first so that the
  // service-specific onInit() hook (called last, below) may use any of them.

  // --- MySQL ---
  if (dbSettings_)
  {
    mysql_ = std::make_unique<MysqlClient>(dbSettings_);
    if (!mysql_->connect())
    {
      spdlog::error("Failed to connect to MySQL");
      return false;
    }
  }

  // --- PostgreSQL ---
  if (postgresSettings_)
  {
    postgres_ = std::make_unique<PostgresClient>(postgresSettings_);
    if (!postgres_->connect())
    {
      spdlog::error("Failed to connect to PostgreSQL");
      return false;
    }
  }

  // --- Redis ---
  if (redisSettings_)
  {
#ifdef BOXPP_WITH_REDIS
    redis_ = std::make_unique<RedisClient>(redisSettings_);
    if (!redis_->connect())
    {
      spdlog::error("Failed to connect to Redis");
      return false;
    }
#else
    spdlog::error("'redis' settings present but the boxpp service runtime was built without Redis support "
                  "(BOXPP_WITH_REDIS=OFF)");
    return false;
#endif
  }

  // --- RabbitMQ: connect, register consumers, run the event loop ---
  if (rabbitMQSettings_)
  {
    rabbitmq_ = std::make_unique<RmqClient>(rabbitMQSettings_);
    if (!rabbitmq_->connect())
    {
      spdlog::error("Failed to connect to RabbitMQ");
      return false;
    }
    setupRmqRoutes();
    rabbitmqEventThread_ = std::thread([this]() { rabbitmq_->runEventLoop(); });
    spdlog::info("RabbitMQ event loop started");
  }

  // --- WebSocket: create, register handlers, start serving ---
  if (wsSettings_)
  {
    wsServer_ = std::make_unique<WsServer>(wsSettings_);
    setupWsRoutes();
    wsServer_->start();
    spdlog::info("[ws] server started on port {}", wsSettings_->port());
  }

  // --- Telegram bot: create, register commands, start long-polling ---
  if (tgBotSettings_)
  {
    tgBot_ = std::make_unique<TgBotClient>(tgBotSettings_);
    // Register the service's command handlers (declared via BOXPP_TG_COMMAND).
    setupTgBotRoutes();
    if (!tgBot_->start())
    {
      spdlog::error("Failed to start Telegram bot");
      return false;
    }
  }

  // --- Chron scheduler: always available; register jobs and start. ---
  setupChronRoutes();
  chronScheduler_.start();

  // --- HTTP: create, register routes, bind the endpoint and start serving on
  // background worker threads (non-blocking, like every other subsystem). ---
  if (httpSettings_)
  {
    httpServer_ = std::make_unique<HttpServiceBase>();
    setupHttpRoutes();
    httpServer_->init(Pistache::Address(Pistache::Ipv4::any(), Pistache::Port(httpSettings_->service_port())),
                      httpSettings_->threads_count());
    httpServer_->start(); // non-blocking: serves on its own worker threads
    spdlog::info("[http] server listening on port {}", httpSettings_->service_port());
  }

  // Service-specific initialization (user hook), called LAST — every configured
  // subsystem is already created, wired and running, so onInit() may use any of
  // them (query DB/Redis, publish over RabbitMQ/WebSocket, schedule work, ...).
  spdlog::info("Calling onInit() for service initialization");
  if (!onInit())
  {
    spdlog::error("Service initialization failed");
    return false;
  }

  spdlog::info("Service '{}' started successfully", serviceName_);

  // Run until a shutdown signal is received. This wait loop is the single
  // mechanism that keeps the process alive; it is independent of any individual
  // subsystem — in particular it does NOT rely on the HTTP server. Every
  // subsystem (HTTP included) runs on its own background threads until then.
  while (!isShutdownRequested())
  {
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
  }

  // Shutdown was requested → tear everything down (onShutdown() runs first).
  stop();
  return true;
}

void BaseService::stop()
{
  if (shutdownCalled_)
  {
    return;
  }
  shutdownCalled_ = true;

  spdlog::info("Stopping service '{}'", serviceName_);

  // User cleanup first, while every subsystem is still alive.
  onShutdown();

  // Stop the Telegram bot long-poll first so no new commands arrive mid-teardown.
  if (tgBot_)
  {
    tgBot_->stop();
  }

  // Stop the RabbitMQ event loop and wait for its thread.
  if (rabbitmq_)
  {
    rabbitmq_->stopEventLoop();
  }
  if (rabbitmqEventThread_.joinable())
  {
    rabbitmqEventThread_.join();
  }
  if (rabbitmq_)
  {
    rabbitmq_->disconnect();
  }

  // Stop the WebSocket server.
  if (wsServer_)
  {
    wsServer_->stop();
  }

  // Stop the HTTP server (idempotent; also unblocks serve() if still running).
  if (httpServer_)
  {
    httpServer_->shutdown();
  }

  // Stop the chron scheduler (joins its worker thread).
  chronScheduler_.stop();

  // Disconnect from databases.
#ifdef BOXPP_WITH_REDIS
  if (redis_)
  {
    redis_->disconnect();
  }
#endif
  if (mysql_)
  {
    mysql_->disconnect();
  }
  if (postgres_)
  {
    postgres_->disconnect();
  }

  lifecycle_.cleanup();
  spdlog::info("Service '{}' stopped", serviceName_);
}

bool BaseService::isShutdownRequested() const
{
  return lifecycle_.isShutdownRequested();
}

const std::string& BaseService::getServiceName() const
{
  return serviceName_;
}

} // namespace boxpp
