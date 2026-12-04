# Settings And Codegen

The service runtime is only half of the picture. The settings types it compiles
against, and much of a consumer's model/router code, are **generated** from YAML
by the boxpp generators in `tools/`. This file documents that coupling from the
service runtime's side. The generators and the spec dialect have their own
guideline package (`docs/core/`); do not try to fully re-document them here.

## The Coupling Chain

```text
tools/model_validator_code_generator.py      (generator)
        │  reads
        ▼
service/settings/*.yaml                       (the settings contract)
        │  generate (CMake custom commands in service/CMakeLists.txt)
        ▼
<build>/service/settings_generated/generated/cpp/settings/*.hpp/.cpp
                                              (Ptr/CPtr + read<>() + validators)
        │  compiled into
        ▼
boxpp_service_settings  (OBJECT lib)
        │  linked into
        ▼
boxpp_service (boxpp::service)  →  every consuming service binary
```

Consequences that MUST be respected:

- Service-runtime headers `#include <settings/BaseSettings.hpp>` and
  `"generated/cpp/settings/Settings.hpp"`. These files do **not exist** in the
  source tree. They appear only after a CMake configure/build that runs the
  settings codegen (`boxpp_service_settings_codegen`). Any "the build is broken"
  report must first confirm codegen ran.
- `boxpp_service_settings` deliberately does **not** depend on `boxpp_service`,
  so it can be linked *into* `boxpp_service` without a dependency cycle. Keep it
  that way.

## The Settings Contract

Specs live in `service/settings/`. Current shape:

| Spec | Generated type | Fields (current) |
| --- | --- | --- |
| `BaseSettings.yaml` | `BaseSettings` | `service_name`, `crash_dumps_folder`, `logs_folder` |
| `HttpSettings.yaml` | `HttpSettings` | `service_port` (u16), `threads_count` (u16), `jwt_hs512key`, `jwt_ttl` (i64), `api_key`, optional `log_request` / `log_200` / `log_400` / `log_401` / `log_404` / `log_500` |
| `DbSettings.yaml` | `DbSettings` | `host`, `user`, `password`, `database`, `port` (u16), `debug_on` (bool), `pool_size` (u32) |
| `RedisSettings.yaml` | `RedisSettings` | `host`, `port` (u16), `password`, `db` (i32), `pool_size` (u16) |
| `RmqSettings.yaml` | `RmqSettings` | `host`, `port` (u16), `vhost`, `username`, `password`, `tls` (bool), `heartbeat` (u16), optional `exchange_type` |
| `WsSettings.yaml` | `WsSettings` | `host`, `port` (u16), `tls` (bool), `threads_count` (u16), optional `log_request` / `log_response` |
| `TgBotSettings.yaml` | `TgBotSettings` | `token`, `polling_timeout` (u16), optional `allowed_user_ids`, `log_commands`, `log_messages` |
| `Settings.yaml` | `Settings` (aggregate) | `base` (required) + one list per resource kind: `http`, `mysql`, `postgres`, `redis`, `rabbitmq`, `websocket`, `tgbot`. Each entry has a `name`, and the names must match the spec's `resources:` (see `03-public-api-and-lifecycle.md`) |

Notes:

- The aggregate `Settings.base` is required; every other block is
  `optional<...>`. A consuming service includes only the blocks it uses; omitted
  blocks are not initialized at runtime.
- Per-service settings (e.g. `OrdersServiceSettings`) live alongside the
  service spec under `spec/service/<service_name>/` in the consuming project's
  protocol and are loaded **standalone**, not aggregated into the shared
  `Settings`.
- Generated types expose `Ptr`/`CPtr` aliases and a
  `read<Reader>(json)` method returning `std::optional<std::string>` (the error).
  Load via `boxpp::NlohmannJsonReader`. Treat settings as immutable after load —
  pass `CPtr` everywhere (matches the `BaseService` constructor).

### Changing the settings contract

The settings YAML is a **versioned interface** shared by every service:

| Change | Compatibility | Required actions |
| --- | --- | --- |
| Add a new optional block or optional field | Backward-compatible | Update the YAML; regenerate; wire through `BaseService` only if the service runtime should own it |
| Add a required field to an existing block | **Breaking** — old settings JSON now fails validation | Coordinate with every consumer's settings JSON; announce in the PR |
| Rename / remove / retype a field | **Breaking** | Two-step or coordinated bump across all consumers; never silently rename |

When you change a spec in `service/settings/`, every consuming service picks the
change up on its next build. Additive changes are safe and one-sided; breaking
changes need a coordinated expand-then-contract cycle across consumers' settings
JSON.

## Generated Surface (per service)

`boxpp_generate_protocol()` (`cmake/BoxppCodegen.cmake`), called from a project's
`protocol/CMakeLists.txt`, drives all codegen. For each `*Service.yaml` it
generates: the service interface (`<Name>.hpp/.cpp`), per-endpoint headers under
`endpoints/`, HTTP header models, `ProtobufBindings.hpp`, and C++/TypeScript/QML
client stubs. Models, enums, settings, and protobuf are generated separately and
bundled into `<ServiceName>_generated_code` (router + validators + protobuf) and
`service_protocol_validators` (types only, for tests).

Codegen targets for a consumer service:

```bash
cmake --build build --target <ServiceName>_service_codegen   # one service
cmake --build build --target service_protocol_codegen        # everything
```

Two layouts are supported during migration and both are current:

- flat (legacy): `spec/service/<ServiceName>.yaml`
- nested (new): `spec/service/<service_name>/<ServiceName>.yaml`

Do not "clean up" one into the other as a drive-by; the CMake globs handle both.

## Service Spec Conventions (boxpp, not Swagger)

Service YAML is Swagger-inspired but simplified (see `docs/ServiceStructure.md` for the
full reference). Key house rules a service-runtime change or a new endpoint must honor:

- Models live in `spec/models/`, referenced by name — not inline in the service
  spec.
- The media type is the key of the model, for the body and the response alike:
  `- application/json: SomeRequest` and `"200": {application/json: SomeResponse}`
  (`application/x-protobuf:` for protobuf). This is the only notation — the generator
  rejects Swagger's `schema:`/`$ref:`, `type:` responses, `body:`/`in:` parameters and
  `consumes:`/`produces:` lists. Body and header params are required
  (`required: false` relaxes a header).
- `authorization: { type: jwt | api_key }` (or omit for none) injects the auth check
  into the generated endpoint header — see `05-routing-and-serialization.md`.

## Never Hand-Edit Generated Output

Everything under `generated/` and the compiled protobuf (`*.pb.cc/.pb.h/.proto`) is
overwritten on configure/build and is git-ignored in this repo (`.gitignore`).
Change the YAML spec or the generator (in `tools/`), never the emitted file.
