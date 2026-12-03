# AGENTS.md — boxpp

boxpp is a YAML-spec-driven C++ service framework in one repository:

- `core/` — `boxpp::core`: runtime library of models, validators, readers/writers,
  the adapter registry, and the optional HTTP client transport.
- `tools/` + `cmake/` — the Python YAML→code generators and their CMake wiring
  (`cmake/BoxppCodegen.cmake`, `boxpp_generate_protocol()`).
- `service/` — `boxpp::service`: the service runtime (lifecycle, HTTP/Pistache,
  WebSocket, RabbitMQ, optional Redis, MySQL, PostgreSQL, Telegram bot, chron scheduler,
  routing macros, auth, logging, crash handling) and its settings specs
  (`service/settings/*.yaml`).
- `examples/demo_service/` — reference service; agent instructions for building
  and running it are in `examples/demo_service/AGENTS.md`.

## Where To Start Reading

- Root `README.md` for the philosophy, the full public API tour, and build steps.

Core (`core/`, `tools/`, `cmake/`):

- `docs/core/project-guidelines/README.md`
- `docs/core/project-guidelines/01-project-map.md`
- `docs/core/project-guidelines/03-spec-and-codegen.md` (codegen work)
- `docs/core/project-guidelines/04-runtime-library-and-adapters.md` (library work)
- `docs/core/project-guidelines/05-consumer-integration.md`
- `docs/core/project-guidelines/10-code-conventions-and-idioms.md`
- `docs/core/ai/review-guidelines.md` for review work

Service runtime (`service/`):

- `docs/service/project-guidelines/README.md`
- `docs/service/project-guidelines/01-project-map.md`
- `docs/service/project-guidelines/03-public-api-and-lifecycle.md`
- `docs/service/project-guidelines/04-settings-and-codegen.md`
- `docs/service/project-guidelines/05-routing-and-serialization.md`
- `docs/service/project-guidelines/10-code-conventions-and-idioms.md`
- `docs/service/ai/review-guidelines.md` for review work

## Project Rules

Contract and code generation:

- boxpp is a **runtime C++ library** *and* a **YAML→code generator**. The spec
  dialect, the generated code shape, and the `boxpp::` runtime API are the public
  contract — change them deliberately and document them.
- Never commit generated code: `**/generated/`, `*.pb.*`, `*.proto` stay ignored.
  Never hand-edit generated output; change the YAML spec or the generator.
- A generator change needs a `core/tests/spec/` fixture and a test that compiles/
  exercises the emitted code.
- Types: every generator resolves field types through `tools/boxpp_types.py`
  (spec/types + boxpp's `uuid`, `base64`, `timestamp`, `ms`). Derived types may
  only narrow constraints, and generated strong types have **no conversions**
  to or from other types — keep it that way.
- Derived models (`type: <ParentModel>`) are flattened by `tools/boxpp_models.py`
  for every generator; they may only narrow what they inherit, and the only
  conversion to the parent is the explicit `XxxValidator::toParent(model)`.

Core library:

- The library is `noexcept` and no-throw at the field/object boundary; return
  errors as `std::optional<std::string>`, never throw (the one exception is the
  deliberate duplicate-adapter-registration throw).
- Verify adapter-touching changes with **both** JSON adapters
  (`BOXPP_USE_RAPIDJSON_ADAPTER` off and on).
- Adapter folders are named source first, then library: `adapters/json/nlohmann/`,
  `adapters/json/rapidjson/`, `adapters/redis/cpp_redis/`, `adapters/mysql/sqlpp/`,
  `adapters/postgres/sqlpp/`. SQL adapter changes are verified against **both**
  databases (the `*_integration` tests run against real MySQL and PostgreSQL in
  the demo Dockerfile's tester stage).
- Guard libcurl code with `BOXPP_HAS_CURL_TRANSPORT`; generated clients depend on
  `IHttpTransport`, not libcurl directly.

Service runtime:

- The service runtime is a foundation layer: name the blast radius (which services
  break) before changing any public symbol; prefer backward-compatible changes.
- Trust **code** over `docs/ServiceStructure.md`; verify lifecycle claims (what
  `BaseService::start()` does) in `service/src/BaseService.cpp`.
- Resources (HTTP servers, MySQL/PostgreSQL/Redis, RabbitMQ connections, WebSocket
  servers, Telegram bots) are declared by name in the service spec's `resources:`
  and configured by name in the settings; `start()` refuses a mismatch. Use the
  generated typed accessors (`ordersPostgres()`, `cacheRedis()`) over
  `getPostgres("orders")`; never make a resource optional.
- A service owns its databases: migrations in `db/<resource>/migrations`
  (dbmate), the snapshot `db/<resource>/schema.sql` regenerated with
  `tools/boxpp_db.py snapshot` and committed with them, and the sqlpp11 tables
  generated from it at build time (`boxpp_generate_sql_tables`). Never
  hand-write sqlpp11 tables or `CREATE TABLE` in C++, never edit an applied
  migration, and never use another service's tables.
- Keep all Redis code behind `#ifdef BOXPP_WITH_REDIS`; the OFF build must
  compile.
- Treat `service/settings/*.yaml` as a versioned contract; renaming, removing, or
  retyping a field is a breaking change for every service's settings JSON.
- Use only `BOXPP_GET` / `BOXPP_POST` / `BOXPP_GET_WITH_PATH` in HTTP endpoint
  files; keep the auth→validate→time→handle→send order; do not make `HttpResult`
  copy/movable or add members to route helpers.
- Never commit or log JWT/API keys, DB/Redis/RabbitMQ passwords, or full payloads.

Everywhere:

- Use `boxpp::` + trailing-underscore members. Follow the observed style of the
  surrounding code; no `.clang-format` is committed, so standalone formatting is
  not reproducible.
- For every non-doc change, define blast radius and cover regressions inside it.
  For service-runtime changes, verify by compiling at least one service (e.g.
  `examples/demo_service`); build Redis ON and OFF when touching Redis-guarded
  code.
- Update the matching project guidelines (and root `README.md`) when the dialect,
  generated shape, runtime API, settings contract, build, tests, or review rules
  change.

Cursor rules under `docs/core/project-guidelines/agent-entrypoints/cursor-rules/`
and `docs/service/project-guidelines/agent-entrypoints/cursor-rules/` are passive
templates — do not install into `.cursor/rules/` unless the user asks.
