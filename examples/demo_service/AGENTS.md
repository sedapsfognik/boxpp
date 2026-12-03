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
- For the full local stack (Redis, MySQL, PostgreSQL, RabbitMQ, demo_service):

  ```sh
  docker compose -f examples/demo_service/docker/docker-compose.yml up --build
  ```

  (run without `-d` so the logs stay in the terminal, or follow with `docker compose logs -f`).
  The service refuses to start unless every resource its spec declares
  (`resources:` in `protocol/spec/service/DemoService.yaml`) has an entry in
  the settings — including the `main` Telegram bot, so put a real bot token in
  `docker/settings.docker.json` (`tgbot[0].token`) before starting it.
  Ports: 9080 `public` HTTP (health), 9081 `admin` HTTP (echo, notes; API key),
  9002 WebSocket.
