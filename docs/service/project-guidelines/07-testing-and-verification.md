# Testing And Verification

## Current Reality

- There are **no committed test sources** for the service runtime. `service/tests/`
  contains only `E2E_TEST_PLAN.md` — an aspirational plan (GTest + libcurl harness,
  DB/Redis fixtures, lifecycle/routing/auth/serialization/concurrency suites). Treat
  it as a design target, not as existing coverage. Do not claim "tests pass" for the
  service runtime.
- `gtest` is present as a Conan dependency for boxpp core's suite
  (`boxpp_core_tests`). The service runtime itself is verified today primarily
  through **compilation in a consumer** (`examples/demo_service`) and through the
  core test suite.

## How to Verify a Change

Pick verification from the blast radius of the change:

| Change | Minimum verification |
| --- | --- |
| Any hand-written `.hpp`/`.cpp` | `clang-format` clean (`boxpp_service_format` / `.clang-format`) + compiles |
| Public API signature / lifecycle | Build **at least one consumer** (e.g. `examples/demo_service`) against the change; confirm it still compiles and links |
| Routing macro change | Compile a consumer's endpoint TUs; a macro regression only surfaces at instantiation, not in the service runtime alone |
| Settings YAML change | Regenerate (`boxpp_service_settings_codegen`), rebuild a consumer, and update every consumer's settings JSON if the change is breaking |
| Redis-guarded code | Build **both** `BOXPP_WITH_REDIS=ON` and `OFF` — the OFF build must still compile |

Because this is a foundation library, "compiles in isolation" is necessary but not
sufficient: the macros and templates are only fully instantiated inside a consumer.

## Building a Consumer Against Local Changes

`examples/demo_service` is built from the repository root together with the
runtime (`BOXPP_BUILD_EXAMPLES`, on by default when boxpp is the top-level
project), so a normal root build exercises your local changes:

```bash
cmake --build build --target demo_service
```

Or build it in Docker from the repository root (this also builds and runs
`boxpp_core_tests`):

```bash
docker build -f examples/demo_service/docker/Dockerfile.builder -t demo-service .
```

An external service that vendors boxpp (`add_subdirectory(boxpp)`) can point that
copy at your working tree and rebuild with its normal codegen targets.

## If You Add Tests Here

Follow `E2E_TEST_PLAN.md`'s structure and phase split:

- **Phase 1 (unit, no external deps):** settings validation, JSON/protobuf
  round-trips, `MysqlConnectionGuard` RAII/move, `HttpResult` semantics. These
  should run with no live MySQL/Redis/RabbitMQ.
- **Phase 2 (integration):** connection pool, Redis ops, HTTP routing/auth against a
  running service.
- **Phase 3 (e2e):** lifecycle, concurrency, crash recovery.

Prefer isolating logic so Phase 1 needs no live infrastructure. Wire new test
sources into a `service/tests/CMakeLists.txt` and update `E2E_TEST_PLAN.md` and this file.

## Verification Honesty

State exactly what you ran. If dependencies or infra blocked a build, report the exact
command not run and the residual risk rather than implying verification you did not
perform.
