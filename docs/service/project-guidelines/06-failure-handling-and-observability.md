# Failure Handling And Observability

Because every service inherits these behaviors, failure handling here must be
predictable and must never silently swallow errors.

## Startup Failure

`BaseService::start()` fails **loudly and early**, returning `false` (which the
consumer must translate into a non-zero exit):

- lifecycle init failure → `false`;
- any configured client (`MysqlClient`/`RedisClient`/`RmqClient`) `connect()`
  failure → `spdlog::error` + `false`;
- `onInit()` returning `false` → `false`.

Do not add a startup path that logs a failure but returns `true`, and do not build a
client whose settings block is absent. A service that reports "started" must have
every configured dependency connected.

## Connection Semantics Per Client

| Client | On connect failure | Notes for reviewers |
| --- | --- | --- |
| `MysqlClient::connect()` | catches `sqlpp::exception` / `std::exception`, logs, clears the pool, returns `false` | Builds `pool_size` connections eagerly; `acquireConnection()` **blocks** (condition variable) when the pool is exhausted — a leaked `MysqlConnectionGuard` can deadlock other requests |
| `RmqClient::connect()` | catches `std::exception`, logs, returns `false` | Sets `connected_ = true` after building channel objects; `start()` then runs the event loop on the client's own thread. Publish/ack/nack are the durability levers |
| `RedisClient::connect()` | catches, logs, returns `false`; also verifies with AUTH/SELECT/PING | Connection-dropped callback sets `connected_ = false` |

`MysqlConnectionGuard` is RAII: it returns the connection to the pool in its
destructor. Always let it go out of scope; never detach a raw connection from it.

## Logging

- The single `Logger` built by `BaseService` registers itself as the spdlog
  **default** logger. Log through the free functions: `spdlog::info(...)`,
  `spdlog::warn(...)`, `spdlog::error(...)`. Do not create ad-hoc loggers and do not
  reach for `getLogger().get()` unless you specifically need the instance.
- `Logger` writes rotating files under `logs_folder` prefixed with `service_name`.
- **Never log secrets or full payloads.** `jwt_hs512key`, `api_key`, DB/Redis/RabbitMQ
  passwords, and full request/response bodies are sensitive. Note that
  `BaseService::start()` deliberately logs only non-secret settings (name, threads,
  folders, JWT TTL, DB host/port/name) — keep new startup logging to that standard.

## Crash Handling

`CrashHandler` is a **minimal** signal-based handler (no Breakpad/Crashpad). It
captures fatal signals and writes a report (with a backtrace) to `crash_dumps_folder`.
`ServiceLifecycle::initialize()` treats crash-handler init failure as non-fatal (warn
+ continue). Signal handlers for graceful shutdown (`SIGTERM/INT/HUP/QUIT`) are
installed unconditionally and route through the single `ServiceLifecycle` instance.

## Request-Level Observability

- Handlers return `HttpResult`; the routing layer converts errors to a JSON body
  `{ "error": ..., "debug_data": { "handler_fn_ms": <int> } }` with the result's HTTP
  code.
- Successful JSON responses get `debug_data.handler_fn_ms` injected (best-effort;
  non-JSON bodies pass through unchanged). This timing field is part of the observed
  response shape — consumers and tests may depend on it, so preserve it.
- Validation and auth failures produce descriptive `400`/`401` bodies from the
  macros; do not replace these with opaque codes.

## What Is Not Here (yet)

There is no metrics exporter, tracing, retry policy, DLQ, or circuit breaker in
the service runtime today. If a service needs those, build them in the service (or propose
them as a deliberate service-runtime addition with a decision record), and do not claim
they exist at this layer. `service/tests/E2E_TEST_PLAN.md` describes desired resilience
tests, not implemented behavior.
