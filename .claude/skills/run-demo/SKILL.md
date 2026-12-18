---
name: run-demo
description: Build the boxpp demo service in Docker with the log visible to the user, bring up its local environment with Terraform, and live-test its transports (HTTP, WebSocket, RabbitMQ, Telegram, chron). Use after any change that has to be verified in the running service, or when asked to build, run or test the demo.
---

# Build, run and live-test the demo

The rules in `examples/demo_service/CLAUDE.md` apply.

## 1. Build, with the log in front of the user

1. Finish every other shell command first.
2. Run the build in a **visible terminal tab** (the Terminal panel's
   `run_in_terminal`), never in a background shell writing to a file:
   ```sh
   docker build -f examples/demo_service/docker/Dockerfile.builder -t demo-service --progress=plain .
   ```
3. Bring that tab to the front. Wait by reading the tab's output, with a long
   wait per read. Never type into the tab while the build runs.
4. The build is done when the tab shows the prompt again. Look for:
   - Python: `Ran N tests … OK`
   - C++: `[  PASSED  ] N tests.`
   - an error: `error:` or `ERROR`, or a failed test name

   Report the counts.

## 2. Bring up the environment

The bot tokens are secrets. Read them from wherever the user put them (for
example a scratchpad file) into a shell variable. Never echo them, and never write
them into the repository, a settings file or a commit:

```sh
export TF_VAR_tgbot_tokens="{main=\"$MAIN_TOKEN\", support=\"$SUPPORT_TOKEN\"}"
tools/boxpp-terraform -chdir=examples/demo_service/infra/local init     # once
tools/boxpp-terraform -chdir=examples/demo_service/infra/local apply -auto-approve
docker logs demo-service-service 2>&1 | tail -40
```

A healthy start logs every resource by name, `Calling onInit()` and
`Service '<name>' started successfully`. A missing resource is named in
the log.

## 3. Live checks per transport

Run only the checks for what changed, plus `/health`.

- **HTTP:**
  - `curl -s localhost:9080/health`
  - Admin calls on `:9081` need the key. Read it from the container
    (`docker exec demo-service-service cat /app/config/settings.json`) into a
    variable, without printing it.
  - Check every case: 200, 400 (bad input, for example a non-UUID path), 401
    (no key), 404 (the path called on the wrong server); an unknown note id is 200 with `null` (a read,
    `json::optional<Note>`).
- **WebSocket:**
  - Connect to `ws://localhost:9002/public` and `ws://localhost:9003/admin` with a
    short client script.
  - Send `{"type_id": n, "id": 7, "data": {…}}` and check that the reply echoes
    `type_id` and `id`.
  - Errors to check: an unknown type_id, a bad `id`, invalid data.
- **RabbitMQ:**
  - Publish with `rabbitmqadmin` inside `demo-service-rabbitmq-bus`, using
    `$RABBITMQ_DEFAULT_USER` / `$RABBITMQ_DEFAULT_PASS`:
    `publish exchange=demo.events routing_key=demo.commands.x payload='{"type_id":1,"text":"hi"}'`.
  - Follow the chain in the service log (command → event → event handler).
  - Check the Redis counter (`demo:notes_stored`) in the `cache` container.
  - A bad message must be nacked, with the reason logged.
- **Telegram:**
  - Check each bot's menu with `getMyCommands`. Call it from the shell with the
    token from the variable, without printing the URL.
  - Ask the user to send the commands to the bots, then read the service log.
- **Chron:** the heartbeat logs once at start and then every minute.

Report each check as passed or failed with the evidence: status code, reply
or log line.
