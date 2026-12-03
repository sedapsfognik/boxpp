# AGENTS.md — boxpp service runtime

The boxpp service runtime (`service/`, `boxpp::service`) is the shared C++ service
foundation (lifecycle, HTTP/Pistache, WebSocket, RabbitMQ, optional Redis, MySQL,
Telegram bot, chron scheduler, routing macros, auth, logging, crash handling, and
the settings models generated from `service/settings/*.yaml`). Changes here ripple
across every consuming service.

Start with these project-local docs before changing code:

- `docs/service/project-guidelines/README.md`
- `docs/service/project-guidelines/01-project-map.md`
- `docs/service/project-guidelines/03-public-api-and-lifecycle.md`
- `docs/service/project-guidelines/04-settings-and-codegen.md`
- `docs/service/project-guidelines/05-routing-and-serialization.md`
- `docs/service/project-guidelines/10-code-conventions-and-idioms.md`
- `docs/service/ai/review-guidelines.md` for review work

Project rules:

- This is a foundation library: name the blast radius (which consumers break) before
  changing any public symbol; prefer backward-compatible changes.
- Configure and build before any settings or codegen claim — the generated
  `settings/*.hpp` headers exist only in the build tree.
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
- Treat `service/settings/*.yaml` as a versioned contract; breaking changes affect
  every consumer's settings JSON.
- Use only `BOXPP_GET` / `BOXPP_POST` / `BOXPP_GET_WITH_PATH` in endpoint files; keep
  the auth→validate→time→handle→send order; do not make `HttpResult` copy/movable
  or add members to route helpers.
- Never commit or log JWT/API keys, DB/Redis/RabbitMQ passwords, or full payloads.
- Never hand-edit `generated/` or `*.pb.*`; change the YAML spec or the generator.
- Match the existing style (no `.clang-format` is committed); use `boxpp::` +
  trailing-underscore members.
- For any non-doc change, verify by compiling at least one consumer (e.g.
  `examples/demo_service`); build Redis ON and OFF when touching Redis-guarded code.
- Update the matching guideline (and `docs/ServiceStructure.md` where it overlaps)
  when behavior, the public API, the settings contract, codegen wiring, tests, or
  review rules change.

Cursor rules under `docs/service/project-guidelines/agent-entrypoints/cursor-rules/`
are passive templates — do not install into `.cursor/rules/` unless the user asks.
