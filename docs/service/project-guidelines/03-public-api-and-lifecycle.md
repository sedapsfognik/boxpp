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
| `boxpp::BaseService` | `BaseService.hpp` | Owns settings, `Logger`, `ServiceLifecycle` and the named resources (HTTP servers, MySQL/PostgreSQL/Redis clients, RabbitMQ connections, WebSocket servers, Telegram bots), created in `start()`; pure-virtual `onInit()` / `onShutdown()` |
| Generated `MyService` interface | `boxpp_generate_protocol()` codegen | Endpoint handler declarations + `setupRoutes()` body |
| Hand-written impl | consumer `src/` | Handler bodies + `onInit`/`onShutdown` |

## `boxpp::BaseService`

```cpp
BaseService(Settings::CPtr settings, DeclaredResources declared);
```

The generated service calls it as `BaseService(std::move(settings), declaredResources())`.
`settings` is the whole validated `Settings` aggregate. `declared` lists the names the
service spec declares in its `resources:` block. The constructor builds the `Logger`
and the `ServiceLifecycle` from `settings->base()`. No resource is created here.

### Named resources (`Resources.hpp`)

A service uses any number of resources of each kind: `http`, `mysql`, `postgres`,
`redis`, `rabbitmq`, `websocket`, `tgbot`. Each resource has a name.

- **Spec.** `resources: {postgres: [orders], redis: [cache, sessions], http: [public, admin]}`.
- **Settings.** One list per kind, with one entry per declared name:
  `"redis": [{"name": "cache", …}, {"name": "sessions", …}]`.
- **Required.** A declared resource is required. There is no optional resource:
  if a service uses a cache, the cache must be there. `start()` refuses to start on:
  - a declared name that has no settings entry
  - a settings entry whose name the spec does not declare
  - two settings entries with the same name

  It logs every mismatch before it connects anything.
- **Endpoints.** Each endpoint names the resource it runs on, in its key:
  `http/<server>/<method>/<path>`, `ws/<server>/<Model>`, `tgbot/<bot>/<Model>`,
  `rmq/<connection>/<queue>/<Model>` (plus `response.connection:` for where an
  RMQ response is published; it defaults to the consuming connection). An HTTP
  server's paths carry no `/public` / `/private` prefix: its port separates it.

  The name is always written out, also when only one resource of that kind is
  declared (for the reviewer). The generator rejects an unknown or missing name.
  A WebSocket message type names its server in the key: `ws/<server>/<Model>`
  (clients connect to `/<server>`). `<Model>` is a message of a family — a base
  model with a `unique: override` integer field that each message fixes with
  `const:` (the envelope's type_id, unique within the family); one server takes
  one family (`service_code_generator.message_types` / `_collect_ws_operations`).
  A Telegram command is the same with a string field: `tgbot/<bot>/<Model>`,
  `<Model>` fixing its family's `unique: override` command field with
  `const: <command>` (`[a-z0-9_]{1,32}`), its `description` being the menu text;
  one bot takes one family, `tgbot/<bot>/text` is its plain-text handler
  (`_collect_tgbot_operations`). `TgBotClient` parses the text (`TgText.hpp`),
  runs the command's handler or answers with the menu, and publishes the menu
  on start (`setMyCommands`).
  A RabbitMQ queue is `rmq/<connection>/<queue>` with its `bindings:`
  (exchange + routing key, wildcards allowed); each message it takes is
  `rmq/<connection>/<queue>/<Model>`. Several messages on a queue are one
  family (any integer or string `unique: override` field, read from the body);
  routing keys live in the spec, never in models. One consumer per queue
  (`BOXPP_BIND_REGISTERED_RMQ_ROUTES` with the generated `RmqQueueDef` table,
  `RmqDispatch.hpp`); a handler without `response:` returns `boxpp::RmqAck`.
- **Per-resource settings.** An endpoint uses its own server's or bot's settings:
  the HTTP API key / JWT key and log flags, the WS and Telegram log flags.

### Accessors

By name, on `BaseService` (an unknown name throws `std::logic_error` naming the service and what it declares):

```cpp
HttpServiceBase& getHttpServer(std::string_view name) const;  HttpSettings::CPtr  getHttpSettings(name) const;
MysqlClient&     getMysql(std::string_view name) const;       DbSettings::CPtr    getMysqlSettings(name) const;
PostgresClient&  getPostgres(std::string_view name) const;    DbSettings::CPtr    getPostgresSettings(name) const;
RedisClient&     getRedis(std::string_view name) const;       RedisSettings::CPtr getRedisSettings(name) const;
RmqClient&       getRmq(std::string_view name) const;         RmqSettings::CPtr   getRmqSettings(name) const;
WsServer&        getWsServer(std::string_view name) const;    WsSettings::CPtr    getWsSettings(name) const;
TgBotClient&     getTgBot(std::string_view name) const;       TgBotSettings::CPtr getTgBotSettings(name) const;
```

The generated service also has one typed accessor per declared name. A typo in the name
is then a compile error, so prefer these in handlers:
`ordersPostgres()`, `cacheRedis()`, `adminHttp()`, `busRmq()`, `publicWs()`, `supportTgBot()`.

The name is turned into camelCase and the kind is appended. Inside a Telegram handler,
`bot()` returns the bot that received the message.

Other accessors:
- `getSettings()`, `getBaseSettings()`, `getDeclaredResources()`
- `getLogger()`, `getServiceName()`, `getChronScheduler()`, `isShutdownRequested()`

Pure-virtual extension points (override in the consumer):

```cpp
virtual bool onInit()  = 0;   // return false to abort startup
virtual void onShutdown() = 0;
```

### `start()`

1. `lifecycle_.initialize()` (crash handler and signal handlers).
2. Checks the settings against the declared resources. On any mismatch it logs every
   problem and returns `false`.
3. Logs each resource by name. Passwords and tokens are left out.
4. Connects every MySQL, PostgreSQL and Redis resource. The first failure returns `false`.
5. RabbitMQ: connects every connection, calls `setupRmqRoutes()` once, then calls
   `start()` on each; every connection runs its event loop on its own thread.
6. WebSocket: creates every server, calls `setupWsRoutes()`, then starts every server.
7. Telegram: creates every bot, calls `setupTgBotRoutes()`, then starts every bot. A
   failed `getMe` returns `false`.
8. Chron: `setupChronRoutes()` and `chronScheduler_.start()`.
9. HTTP: creates every server, calls `setupHttpRoutes()`, then binds and starts each
   server on its own port.
10. Calls `onInit()`. Every resource is already up at this point.
11. Waits for a shutdown signal, then calls `stop()`.

### `stop()`

Idempotent. It runs these steps in order:

1. `onShutdown()`
2. stops the bots
3. disconnects every RMQ connection (which stops and joins its event loop first)
4. stops the WS servers
5. stops the HTTP servers
6. stops the chron scheduler
7. disconnects Redis, MySQL and PostgreSQL
8. `lifecycle_.cleanup()`

Every resource owns its threads and stops them in its own destructor
(`RmqClient`, `WsServer`, `TgBotClient`, `ChronScheduler`), so a `start()` that fails
half-way needs no cleanup in `BaseService`.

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
| `PostgresClient` + `PostgresConnectionGuard` | `PostgresClient.hpp` | Same pool model as `MysqlClient`; one per `postgres` settings entry (a `DbSettings`) | `getPostgres(name)` / the generated `<name>Postgres()` |
| `RmqClient` | `RmqClient.hpp` | `connect()` builds the AMQP address + channel; `start()` runs the event loop on the client's own thread; `stop()` / `disconnect()` / the destructor stop and join it | non-copyable; declare/consume/publish/ack/nack API; TLS/heartbeat from settings |
| `RedisClient` | `RedisClient.hpp` | `connect()` creates a redis-plus-plus pool of `pool_size` connections (password, `db`) and checks it with `PING` | `getClient()` → `sw::redis::Redis&`, thread-safe; `getRedis(name)` / the generated `<name>Redis()` |
| `Logger` | `Logger.hpp` | Constructed in `BaseService`; registers itself as spdlog default | log through `spdlog::info/warn/error`, not the instance |
| `CrashHandler` | `CrashHandler.hpp` | Static; minimal signal-based dumps (no Breakpad/Crashpad) | `initialize(dumpPath)` / `shutdown()` |

Full connection/error semantics live in `06-failure-handling-and-observability.md`.
