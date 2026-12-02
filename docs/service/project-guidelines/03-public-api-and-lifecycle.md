# Public API And Lifecycle

This is the most important file for anyone changing the service runtime. Everything here
is a **public contract**: consumers depend on these signatures and behaviors.

## The Layered Service Model

A concrete service composes two base classes:

```cpp
class MyService : public HttpServiceBase, public boxpp::BaseService { ... };
```

| Layer | Header | Responsibility |
| --- | --- | --- |
| `HttpServiceBase` (global ns) | `HttpService.hpp` | Owns the Pistache `Http::Endpoint` + `Rest::Router`; `init(threads)`, `start()`, `shutdown()`; pure-virtual `setupRoutes()` |
| `boxpp::BaseService` | `BaseService.hpp` | Owns settings, `Logger`, `ServiceLifecycle`, and (lazily) `MysqlClient`/`RedisClient`/`RmqClient`; pure-virtual `onInit()` / `onShutdown()` |
| Generated `MyService` interface | `boxpp_generate_protocol()` codegen | Endpoint handler declarations + `setupRoutes()` body |
| Hand-written impl | consumer `src/` | Handler bodies + `onInit`/`onShutdown` |

## `boxpp::BaseService`

```cpp
explicit BaseService(
    BaseSettings::CPtr baseSettings,
    std::optional<AuthSettings::CPtr>       authSettings     = std::nullopt,
    std::optional<RedisSettings::CPtr>      redisSettings    = std::nullopt,
    std::optional<DbSettings::CPtr>         dbSettings       = std::nullopt,
    std::optional<::RabbitMQSettings::CPtr> rabbitMQSettings = std::nullopt);
```

- Only `BaseSettings` is mandatory; the rest are optional blocks. The constructor
  eagerly builds the `Logger` (in `logs_folder`, prefixed with `service_name`) and
  the `ServiceLifecycle` (with `crash_dumps_folder`).
- **The infra clients are NOT built in the constructor.** They are constructed
  inside `start()`, and only when the matching optional settings block was supplied
  (see below).
- Note the constructor takes the settings blocks **individually**, not the aggregate
  `Settings`. It does **not** take `HttpSettings` — the HTTP port is consumed by the
  generated service layer via `HttpServiceBase`.

Pure-virtual extension points (override in the consumer):

```cpp
virtual bool onInit()  = 0;   // return false to abort startup
virtual void onShutdown() = 0;
```

Accessors: `getBaseSettings()`, `getAuthSettings()`, `getRedisSettings()`,
`getDbSettings()`, `getRmqClientSettings()` (optional ones return `nullptr` when the
block was absent), `getLogger()`, `getServiceName()`, `isShutdownRequested()`, and
the client accessors below.

### `start()` — what it actually does

From `service/src/BaseService.cpp`, `start()`:

1. `lifecycle_.initialize()` (crash handler + signal handlers). Returns `false` if
   that fails.
2. Registers a shutdown callback that calls `this->onShutdown()`.
3. Logs the loaded settings (name, threads, crash/log folders; JWT TTL, DB host/port
   if present).
4. If `dbSettings_` present: builds `MysqlClient` and calls `connect()`; returns
   `false` on failure. Then, if `postgresSettings_` (the `postgres` section) is
   present: builds `PostgresClient` and calls `connect()`; returns `false` on failure.
5. If `redisSettings_` present (and Redis compiled in): builds `RedisClient` and
   `connect()`; returns `false` on failure.
6. If `rabbitMQSettings_` present: builds `RmqClient` and `connect()`; returns
   `false` on failure.
7. Calls `onInit()`; returns `false` if it returns `false`.
8. Returns `true`.

> **Drift alert (code wins).** `docs/ServiceStructure.md` claims
> `BaseService::start()` "orchestrates: onInit() → run server → onShutdown()" and
> "waits for signals," and shows `main.cpp` doing `int exitCode = service->start();`.
> The real `BaseService::start()` returns `bool` and does **not** run the HTTP serve
> loop or block on signals. The blocking HTTP loop lives in
> `HttpServiceBase::start()` → `httpEndpoint_->serve()`, which a consumer invokes
> from its `onInit()`. Because `serve()` is blocking, calling it directly inside
> `onInit()` means the code after `onInit()` in `BaseService::start()` never runs.
> When changing lifecycle, verify the real call graph in code; do not trust the
> `docs/ServiceStructure.md` prose. Reconciling this drift (e.g. documenting a threaded
> serve, or moving the serve loop) is a legitimate improvement — do it deliberately
> and update both this file and `docs/ServiceStructure.md`.

### `stop()`

Idempotent (guards on `shutdownCalled_`): calls `onShutdown()`, disconnects Redis,
MySQL and PostgreSQL, and runs `lifecycle_.cleanup()`. Note it does **not** disconnect
RabbitMQ (the `RmqClient` destructor does that). Preserve this idempotency if
you touch it.

### Client accessors — sharp edge

```cpp
MysqlClient    &getMysql();       // returns *mysql_
PostgresClient &getPostgres();    // returns *postgres_
RmqClient &getRmqClient();    // returns *rabbitmq_
RedisClient    &getRedis();       // #ifdef BOXPP_WITH_REDIS; returns *redis_
```

These dereference `unique_ptr`s that are **only** populated when the matching
settings block was provided and `start()` succeeded. Calling `getMysql()` /
`getRmqClient()` / `getRedis()` when the block was omitted is a **null dereference**.
Consumers must gate on presence (`getDbSettings() != nullptr`, etc.) or on their own
knowledge that the block is configured. When adding a new owned client, follow the
same "settings present → construct in `start()` → accessor" pattern and document the
precondition.

## `boxpp::ServiceLifecycle`

`ServiceLifecycle(crashDumpsFolder)` — installs handlers for `SIGTERM`, `SIGINT`,
`SIGHUP`, `SIGQUIT`; on any of them it logs and calls `requestShutdown()`, which
sets an atomic flag and invokes the registered shutdown callback.

- It is effectively a **singleton** for signal routing: `installSignalHandlers()`
  sets a static `instance_ = this`, and the C signal handler dispatches through it.
  Constructing two `ServiceLifecycle`s means the last one wins the signal routing —
  do not create more than one per process.
- `initialize()` returns `true` even if the crash handler fails (it logs a warning
  and continues without crash dumps). Only preserve/extend this "degrade, don't
  abort" behavior for the crash handler; signal installation is unconditional.

## `HttpServiceBase`

```cpp
explicit HttpServiceBase(const Pistache::Address &addr);
void init(std::size_t threads = 1);   // options: threads + maxRequestSize 1 MiB; calls setupRoutes()
void start();                          // setHandler(router) + serve()  [BLOCKING]
void shutdown();
protected: virtual void setupRoutes() = 0;
```

- `init()` sets `maxRequestSize(1 MiB)` — a real limit; requests above it are
  rejected by Pistache. If a consumer needs larger bodies, that is a service-runtime
  change, not a per-service tweak.
- `start()` calls the blocking `serve()`. If you need non-blocking serving, that is
  a deliberate service-runtime API decision (`serveThreaded()`), not an ad-hoc consumer
  workaround.

## `boxpp::HttpResult<T>`

The typed return value of `BOXPP_*` handlers.

```cpp
HttpResult(Pistache::Http::Code code, std::shared_ptr<T> model);  // success
HttpResult(Pistache::Http::Code code, std::string error);         // error
HttpResult(boxpp::CreateResult<T> createResult);                  // from a validator
bool isError() const; Pistache::Http::Code getHttpCode() const;
const std::shared_ptr<T> &getModel() const; const std::optional<std::string> &getError() const;
```

- **Non-copyable and non-movable, and no default constructor.** A handler must
  construct exactly one `HttpResult` and `return` it directly. You cannot store
  it in a container, reassign it, or `std::move` it. Preserve these deletions — they
  are load-bearing for the routing macros (`05-routing-and-serialization.md`).
- The `CreateResult` constructor maps a validation error to
  `Internal_Server_Error`; a validation failure at the boundary (request parsing) is
  instead reported as `Bad_Request` by the validation macros.

## Infra Clients (summary)

| Client | Header | Connect model | Notes |
| --- | --- | --- | --- |
| `MysqlClient` + `MysqlConnectionGuard` | `MysqlClient.hpp` | `connect()` eagerly builds a fixed pool of `pool_size` sqlpp11 connections | `acquireConnection()` blocks when the pool is exhausted; guard releases on scope exit; `auto_reconnect=false` by design |
| `PostgresClient` + `PostgresConnectionGuard` | `PostgresClient.hpp` | Same pool model as `MysqlClient`, configured by the optional `postgres` settings section (a `DbSettings`) | `isPostgresEnabled()` / `getPostgres()`; `BaseService`'s constructor takes the settings as a defaulted last parameter, so existing callers compile unchanged |
| `RmqClient` | `RmqClient.hpp` | `connect()` builds the AMQP address + channel; the caller drives `runEventLoop()` on its own thread | non-copyable; declare/consume/publish/ack/nack API; TLS/heartbeat from settings |
| `RedisClient` | `RedisClient.hpp` | `connect()` connects, optional AUTH, `SELECT db`, `PING` sanity check | only when `BOXPP_WITH_REDIS`; exposes raw `cpp_redis::client&` |
| `Logger` | `Logger.hpp` | Constructed in `BaseService`; registers itself as spdlog default | log through `spdlog::info/warn/error`, not the instance |
| `CrashHandler` | `CrashHandler.hpp` | Static; minimal signal-based dumps (no Breakpad/Crashpad) | `initialize(dumpPath)` / `shutdown()` |

Full connection/error semantics live in `06-failure-handling-and-observability.md`.
