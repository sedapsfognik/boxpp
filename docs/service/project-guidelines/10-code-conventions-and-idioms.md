# Code Conventions And Idioms

Source of truth is current code. These conventions describe the service runtime.
(Formatting note: the `boxpp_service_format` target runs `clang-format -style=file`,
but **no `.clang-format` is committed in this repo** — it resolves an ancestor config
or the tool default; match existing style.)

## Naming (smallest scale up)

| Scope | Convention | Examples |
| --- | --- | --- |
| Namespace | `boxpp` for library classes | `boxpp::BaseService`, `boxpp::MysqlClient`, `boxpp::HttpResult` |
| Namespace exceptions | `HttpServiceBase` is **global**; `BOXPP_*` macros and `boxpp_*` free helpers are unqualified | existing reality — do not "namespace-clean" repo-wide |
| Types / classes | PascalCase | `RmqClient`, `MysqlConnectionGuard`, `ServiceLifecycle` |
| Methods | camelCase | `onInit`, `getMysql`, `acquireConnection`, `isShutdownRequested` |
| Local variables | camelCase | `settingsPath`, `headerMap`, `deliveryTag` |
| Class data members | trailing underscore | `baseSettings_`, `logger_`, `connected_`, `poolMutex_` |
| Macros | `BOXPP_` prefix, SCREAMING_SNAKE | `BOXPP_POST`, `BOXPP_VALIDATE_body`, `BOXPP_SEND_TYPED_RESPONSE` |
| Free macro helpers | `boxpp_` prefix, snake_case | `boxpp_serialize_model`, `boxpp_extract_headers` |
| Files | PascalCase (SourceFile format) | `BaseService.hpp/.cpp`, `RedisClient.hpp/.cpp` |
| Generated accessors | snake_case matching YAML field | `service_name()`, `jwt_hs512key()`, `pool_size()` |

> Members use a trailing underscore (no `m_` prefix). Match the trailing-underscore +
> `boxpp::` style when adding types.

## Header / Source Layout

- Public headers in `service/include/boxpp/service/`, all `.hpp`, `#pragma once` at the top.
- Implementations in `service/src/`, one `.cpp` per class where a `.cpp` is needed
  (`HttpRoutes.hpp`, `HttpResult.hpp`, and the auth headers are header-only).
- Include order in this repo is loose; group project headers with `<Angle>` includes
  since `service/include/` is a public include dir. Follow the surrounding file.

## Smart Pointers And Const

- Generated models/settings expose `using Ptr = std::shared_ptr<T>;` and
  `using CPtr = std::shared_ptr<const T>;`.
- Settings are immutable after load: pass `Settings`/`*Settings` as `CPtr`
  everywhere (the `BaseService` constructor enforces this).
- Owned infra clients are held as `std::unique_ptr` and exposed by reference; they
  are non-copyable.
- Use `Ptr` for mutable shared ownership of models, `CPtr` for read-only sharing.

## Error Handling Idioms

- Infra `connect()` methods return `bool`, log via `spdlog::error`, and `catch`
  external exceptions (`sqlpp::exception`, `std::exception`) rather than propagating.
- Request handlers return `boxpp::HttpResult<T>`; expected errors are constructed
  as error results with an HTTP code, not thrown.
- Validation/auth macros send the HTTP error and `return` from the handler lambda.
- Serialization throws `std::runtime_error` only on a writer failure (an unexpected
  internal error), not as a normal error channel.

## Logging

```cpp
spdlog::info("Service '{}' started successfully", serviceName_);
spdlog::error("Failed to connect to MySQL");
```

The `Logger` registers as the spdlog default; log through the free functions. Do not
introduce g3log or another framework. Never log secrets or full payloads.

## Comments

- Doxygen-style `/** ... */` blocks are used on several public headers
  (`BaseService.hpp`, `RmqClient.hpp`, `MysqlClient.hpp`) — keep them where they
  explain the public contract.
- Otherwise, comment only non-obvious WHY (e.g. the `auto_reconnect=false` MySQL note,
  the `NullProtoMessage` compile-time reason, the `reinterpret_cast` rationale in
  route macros). Do not restate what well-named code already says.

## Formatting

```bash
clang-format -i -style=file service/include/boxpp/service/*.hpp service/src/*.cpp   # or: cmake --build build --target boxpp_service_format
```

Run clang-format on hand-written sources; match existing formatting. No in-repo
`.clang-format` is committed, so `-style=file` resolves an ancestor config or the
tool default. Never format `generated/`.

## What Not To Cargo-Cult

- Hand-written or third-party-generated clients (e.g. Swagger codegen) — boxpp YAML
  is the contract and the generators live in `tools/`.
- Adding a new logging or error taxonomy — reuse spdlog + `HttpResult`.
