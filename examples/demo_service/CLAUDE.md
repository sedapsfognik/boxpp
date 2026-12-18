# demo_service

The reference service. Every transport (HTTP `public`/`admin`, WebSocket
`public`/`admin`, RabbitMQ `bus`, Telegram `main`/`support`, chron) and every store
(PostgreSQL `notes`, MySQL `audit`, Redis `cache`) is used at least once. The
spec is `protocol/spec/service/DemoService.yaml`. The `run-demo` skill covers building, running
and live-testing it.

## Shape (the reference for every service)

- `src/service/DemoService.hpp`: `class DemoService final : public DemoServiceBase` (the spec generates the
  base), the one entry point to the business logic. Its methods take and return generated models
  (`boxpp::ServiceResult<T>` where they may fail), each defined in its own file, `src/service/<Operation>.cpp`
  (`CreateNote.cpp`, `Heartbeat.cpp`, `NoteText.cpp` for a bot's answer), `DemoService.cpp` holding the
  constructor and `onInit`/`onShutdown`. It holds the storage as a member,
  `storage_`; nothing is global. `main.cpp` is boxpp's generic main, `boxpp::runService<DemoService>`.
- `src/triggers/<EndpointHeaderName>.cpp`: one handler per endpoint, taking `DemoService& service` first and
  answering one call: `return Result::of(service.getNote(query->public_id()));`. A Telegram
  handler replies through its bot's accessor (`service.getMainTgBot()`, `service.getSupportTgBot()`).
  Never put storage calls, SQL or logic in a handler: add a method to `DemoService`.

## Building

- **Docker only**, from the repository root. Never build natively on the host.
- **The user watches the log live.** Run the build in a visible terminal tab,
  bring that tab to the front, and never pipe the build through `tail`/`grep` or
  redirect it to a file. Do other shell work before starting the build. Never
  run anything in the build's tab while it runs, because that sends Ctrl+C.
- **Output stays in colour.** Keep the Dockerfile's colour flags and never strip
  ANSI codes.
- **Tests always build and run.** Every service Dockerfile compiles all test
  targets, `boxpp_core_tests` included, and runs them in a `tester` stage that
  the `runtime` stage copies from. Never disable that or make it a dead end.

## Local environment (Terraform, `infra/local`)

- `infra/local` builds every resource the spec declares through boxpp's
  `local-environment` module. **Never list resources there by hand.** Docker is
  the only prerequisite: `tools/boxpp-terraform` runs Terraform from its image.
- Bot tokens come only from `TF_VAR_tgbot_tokens='{main="…", support="…"}'`.
  Without them the service refuses to start (every resource is required).
- Re-run `apply` after a rebuild or a new migration: dbmate applies only new
  migrations, and the service container is replaced. `destroy` removes everything,
  data volumes included.
- Ports:

  | Port | What |
  | --- | --- |
  | 9080 | HTTP `public` (`/health`; `/notes/feed?access_key=…`, `/echo/bearer`, `/echo/jwt`: the other `auth:` places) |
  | 9081 | HTTP `admin` (echo, notes; `x-api-key`) |
  | 9002 | WebSocket `ws://localhost:9002/public` |
  | 9003 | WebSocket `ws://localhost:9003/admin` |

  `terraform output` shows the database ports. Service logs:
  `docker logs demo-service-service`.
- `terraform.tfstate*` and settings with real values are never committed.

## Databases

- Every read and write goes through `src/storage/DemoStorage.hpp`, the service's one storage class
  (`../../.claude/rules/service-runtime.md`, "Storage"), which `DemoService` holds and calls;
  handlers never touch a database. Every member answers a `boxpp::StorageResult`; PostgreSQL runs on
  a connection boxpp lends (`boxpp::onLentConnection`) and reads through boxpp's generic row readers,
  MySQL inside `boxpp::guardedMysql`, Redis inside `boxpp::guardedRedis`: the storage catches nothing
  itself.
- The service owns its databases. Each `resources.postgres` / `resources.mysql`
  name has its migrations in `db/<resource>/migrations` (dbmate,
  `-- migrate:up` / `-- migrate:down`).
- Create a migration with `tools/boxpp db new examples/demo_service <resource> <name>`.
  After adding or changing one, regenerate the snapshot with
  `tools/boxpp db snapshot examples/demo_service` and commit
  `db/<resource>/schema.sql` with it. `check` fails when a snapshot is stale.
- The build generates the sqlpp11 tables (`db::<resource>::<Table>`,
  `#include "db/notes.h"`) from `schema.sql`. Never hand-write tables or
  `CREATE TABLE` in C++, never edit an applied migration, and never use another
  service's tables.
