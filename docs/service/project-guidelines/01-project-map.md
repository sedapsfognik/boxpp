# Project Map

The service runtime is a small library with a large blast radius. This file is
the map: what lives where, who owns what, and where to start for a given change.

## Top-Level Layout

```text
service/
  include/boxpp/service/   # Public headers, included as <boxpp/service/X.hpp>
    BaseService.hpp        # boxpp::BaseService — lifecycle + owned clients
    HttpService.hpp        # HttpServiceBase — Pistache endpoint + router (global ns)
    ServiceLifecycle.hpp   # boxpp::ServiceLifecycle — signals + crash handler wiring
    HttpRoutes.hpp         # BOXPP_GET / BOXPP_POST macros + validation/serialize helpers
    HttpResult.hpp         # boxpp::HttpResult<T> — typed HTTP handler return
    WsServer.hpp, WsRoutes.hpp, WsResult.hpp          # WebSocket servers (path /<server>), type_id dispatch, BOXPP_WS handlers
    WsEnvelope.hpp         # the {type_id, id, data} message envelope, replies and error replies
    RmqClient.hpp, RmqRoutes.hpp, RmqResult.hpp,      # RabbitMQ client (AMQP-CPP + libevent), BOXPP_RMQ routes,
    RmqDispatch.hpp                                   # one consumer per queue, dispatch by the family field
    ChronScheduler.hpp, ChronRoutes.hpp, ChronResult.hpp  # scheduler + BOXPP_CHRON jobs
    TgBotClient.hpp, TgBotRoutes.hpp, TgText.hpp      # Telegram bots: commands by family, menu, BOXPP_TG_MESSAGE
    JwtAuthorization.hpp   # BOXPP_AUTHORIZE_JWT macro + HMAC-SHA512 helpers
    ApiKeyAuthorization.hpp# BOXPP_AUTHORIZE_API_KEY macro
    Logger.hpp             # boxpp::Logger — spdlog wrapper (registers default logger)
    CrashHandler.hpp       # boxpp::CrashHandler — minimal signal-based crash dumps
    MysqlClient.hpp        # boxpp::MysqlClient + MysqlConnectionGuard (sqlpp11 pool; a `mysql` settings entry)
    Resources.hpp          # named resources: DeclaredResources, NamedResources, the spec/settings name check
    LogPreview.hpp         # boxpp_body_preview: bodies in log lines (UTF-8 kept, control bytes escaped)
    PostgresClient.hpp     # boxpp::PostgresClient + PostgresConnectionGuard (sqlpp11 pool; `postgres` settings)
    RedisClient.hpp        # boxpp::RedisClient — a redis-plus-plus connection pool per `redis` resource
  src/                     # Implementations for the classes above (macros are header-only)
  settings/*.yaml          # The settings contract (BaseSettings, HttpSettings, …, Settings)
  infra/images.json        # Pinned images: Terraform modules + tools/boxpp_db.py snapshots
  infra/modules/docker/    # Terraform: local-environment (reads a service spec's resources: and builds
                           #   its whole local environment) on modules per kind (postgres, mysql,
                           #   redis, rabbitmq, migrations, service)
  CMakeLists.txt           # settings codegen + boxpp_service OBJECT target + Redis option
  tests/E2E_TEST_PLAN.md   # Aspirational test plan; no test sources committed yet
conanfile.txt              # (repository root) full Conan dependency set
cmake/BoxppCodegen.cmake   # boxpp_generate_protocol(), boxpp_generate_sql_tables(): codegen wiring
tools/boxpp_db.py          # a service's migrations: new / snapshot / check (db/<resource>/)
tools/boxpp-terraform      # Terraform from its pinned image (Docker is the only prerequisite)
docs/ServiceStructure.md   # Design overview of the boxpp service pattern (see drift notes)
```

## Ownership Model

| Area | Owner file(s) | Notes |
| --- | --- | --- |
| Service lifecycle | `service/include/boxpp/service/BaseService.hpp`, `service/src/BaseService.cpp`, `ServiceLifecycle.*` | `onInit`/`onShutdown` are the extension points |
| HTTP transport | `service/include/boxpp/service/HttpService.hpp` | Pistache endpoint + router; consumer implements `setupRoutes()` |
| Route declaration | `service/include/boxpp/service/HttpRoutes.hpp` | Header-only macros; the public entrypoints are `BOXPP_GET` / `BOXPP_POST` / `BOXPP_GET_WITH_PATH` |
| AuthN | `Jwt/ApiKeyAuthorization.hpp` | Header-only macros invoked from routing macros |
| Serialization | `service/include/boxpp/service/HttpRoutes.hpp` (`boxpp_serialize_model`, `boxpp_parse_body`) | JSON via nlohmann, protobuf via generated bindings |
| DB access | `MysqlClient.*`, `PostgresClient.*` | sqlpp11 pools; RAII `MysqlConnectionGuard` / `PostgresConnectionGuard` |
| Messaging | `RmqClient.*` | AMQP-CPP; caller drives the libevent loop |
| Cache | `RedisClient.*` | redis-plus-plus pool (`getClient()` → `sw::redis::Redis&`) |
| Settings contract | `service/settings/*.yaml` | Generated into the build tree as `settings/*.hpp` — do not hand-edit generated output |
| Build wiring | `service/CMakeLists.txt`, `cmake/BoxppCodegen.cmake` | OBJECT libraries + codegen custom targets |

## Change Entrypoints

- Adding/altering a lifecycle step, or an owned client → `03-public-api-and-lifecycle.md`.
- Adding a settings field/block, or changing settings codegen → `04-settings-and-codegen.md`.
- Adding a route macro variant, validation, auth, or serialization behavior →
  `05-routing-and-serialization.md`.
- Changing build targets, dependencies, or the Redis toggle → `02-build-and-runtime.md`.
- Error/logging/metrics behavior → `06-failure-handling-and-observability.md`.

## Namespace Note

Most classes live in namespace `boxpp` (e.g. `boxpp::BaseService`,
`boxpp::MysqlClient`). Two public surfaces are intentionally **not** in `boxpp`:

- `HttpServiceBase` — global namespace (`service/include/boxpp/service/HttpService.hpp`).
- All `BOXPP_*` macros and the `boxpp_*` free helper functions in `HttpRoutes.hpp`.

This is existing reality, not a target to "fix" repo-wide. See
`10-code-conventions-and-idioms.md`.
