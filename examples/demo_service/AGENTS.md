# Agent Instructions — demo_service

Agent instructions for building and running `examples/demo_service`. Project-wide
rules are in the root `AGENTS.md`.

## Building

- **Always build via Docker, with logs streamed live to the terminal.** Do not build natively on the host.
- **Logs must always be visible while the build runs.** Never pipe build output through `tail`, `head`, or redirect it to files — that buffers/hides it. Run the raw command with `--progress=plain` and let it stream:

  ```sh
  docker build -f examples/demo_service/docker/Dockerfile.builder -t demo-service --progress=plain .
  ```

- For agents: run docker builds as a background terminal process and poll the terminal output regularly, so the user sees the live log in their terminal the whole time. Never wrap the build in `| tail`, `| grep`, or `> file`.
- For agents: after starting a build, **bring the terminal with the build logs to the front** (make it the active/visible terminal) so the user does not have to switch between terminals to find the latest one. Do all other shell work *before* starting the build, and never run any other command in (or steal focus from) the terminal hosting a running build — that sends Ctrl+C and cancels it.
- **Builds must produce colorful output**, especially for tests. The Dockerfiles force this (`-fdiagnostics-color=always`, `CMAKE_COLOR_DIAGNOSTICS=ON`, `CLICOLOR_FORCE=1`, `--gtest_color=yes` / `GTEST_COLOR=1`); keep those flags when editing Dockerfiles, and never strip ANSI codes from build logs.
- **Tests always build and always run.** Every service Dockerfile must compile all test targets (including `boxpp_core_tests`) and execute them in a `tester` stage that the `runtime` stage depends on (`COPY --from=tester`). Never disable tests, never let the tester stage become a dead-end branch, and never produce an image without green tests.
- For the full local environment — every resource the spec declares (PostgreSQL
  `notes`, MySQL `audit`, Redis `cache`, RabbitMQ `bus`), the databases'
  migrations, and the service — use Terraform (`infra/local`). It reads the
  spec's `resources:` (boxpp's `local-environment` module), so a resource
  declared in the spec is created on the next apply; never list resources in
  `infra/local` by hand. Docker is the only prerequisite:
  `tools/boxpp-terraform` runs Terraform from its image.

  ```sh
  docker build -f examples/demo_service/docker/Dockerfile.builder -t demo-service --progress=plain .
  export TF_VAR_tgbot_tokens='{main="<token of the main bot>", support="<token of the support bot>"}'
  tools/boxpp-terraform -chdir=examples/demo_service/infra/local init
  tools/boxpp-terraform -chdir=examples/demo_service/infra/local apply
  ```

  Re-run `apply` after a rebuild or a new migration: the migrations run again
  (dbmate applies only new ones) and the service container is replaced.
  `destroy` removes everything, data volumes included. Without a bot token the
  service refuses to start (`docker logs demo-service-service` says the `main`
  tgbot is missing): every declared resource is required.
  Ports: 9080 `public` HTTP (health), 9081 `admin` HTTP (echo, notes; API key),
  9002 `public` WebSocket (ws://localhost:9002/public), 9003 `admin` WebSocket
  (ws://localhost:9003/admin); `terraform output` shows the databases' ports.

## Databases

- The service owns its databases: `db/<resource>/migrations` (dbmate,
  `-- migrate:up` / `-- migrate:down`) for every `resources.postgres` /
  `resources.mysql` name. Never hand-write sqlpp11 tables or `CREATE TABLE` in
  C++: the build generates `db::<resource>::<Table>` (`#include "db/notes.h"`)
  from `db/<resource>/schema.sql`.
- After adding or changing a migration, regenerate the snapshot and commit it
  with the migration: `python3 tools/boxpp_db.py snapshot examples/demo_service`
  (`new examples/demo_service notes <name>` creates a migration;
  `check examples/demo_service` fails when a snapshot is out of date).
- Never edit an applied migration; add a new one.
