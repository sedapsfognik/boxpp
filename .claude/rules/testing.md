---
paths:
  - "core/tests/**"
  - "service/tests/**"
  - "**/Dockerfile*"
---

# Tests

All tests live in `core/tests/`, including the ones for the service runtime and the
generators. The Docker build (`examples/demo_service/docker/Dockerfile.builder`)
compiles them, then runs them in its `tester` stage, which the runtime image
depends on. An image therefore only exists when the tests are green.

## Where things go

| Area | Tests |
| --- | --- |
| Generators and their modules | `core/tests/tools/test_*.py` (`unittest`): `test_spec_types`, `test_spec_models`, `test_spec_resources` (`spec/service.py`: service keys for every transport, families), `test_spec_external`, `test_common`, `test_boxpp_db` (`boxpp db`, `boxpp sql-tables`), `test_generators` (each `tools/boxpp` command run as CMake runs it on a temporary protocol; checks what it writes, and the CLI's errors), `test_nothrow_generated` (`tools/boxpp-nothrow` on the C++ every generator writes for the fixtures, boxpp's types, the settings, the demo and the ledger), `test_nothrow` (`tools/boxpp-nothrow` on the repository's hand-written C++, tests included: the no-throw and no-crash policies), `test_layout` (`tools/boxpp-layout`: the file rules, one thing per file, no bodies in headers, public first, members in order), `test_blank_lines` (`tools/boxpp_blank_lines.py`, the step of `tools/boxpp-format` after clang-format: an empty line after every control block, bare scope and multi-line braced statement, and around every multi-line declaration or assignment) |
| Generated C++ | Fixtures in `core/tests/spec/{models,types,enums,external*}`, generated into `core/tests/generated/` at build time. Tests in `core/tests/types/` (derived types, derived models, message families) and `core/tests/model/` |
| Adapters | `core/tests/adapters/<source>/…`. JSON-adapter-specific tests go under a `nlohmann/` or `rapidjson/` folder, so the build picks only the compiled adapter's |
| SQL adapters | `adapters/sql/Sqlpp*BaseTest.cpp`: typed tests run against both databases with mock rows (`adapters/sql/mock/`). `adapters/sql/{mysql,postgres}/*IntegrationTest.cpp`: a real server (the shared cases in `adapters/sql/SqlppIntegrationTest.tpp`), configured by `BOXPP_TEST_{MYSQL,POSTGRES}_{HOST,PORT,USER,PASSWORD,DATABASE}` and skipped without them |
| Redis adapters | `core/tests/adapters/redis/`, need Redis at `localhost:6379` |
| Validators | `core/tests/validators/{field,object,integration}` |
| Generated clients | `examples/demo_service/tests/ClientTest.cpp`: the demo's generated C++ client against a recording transport (`demo_service_client_test`, run in the tester stage): a refused request (400, nothing sent), a `json::optional<Note>` answer (the note, `null`), its at-least-once form and sender (a `CapturingOutboxWriter`) |
| The ledger | `examples/ledger_service/tests/` (`ledger_tests`): unit, operation, property, a differential test (PostgreSQL vs the in-memory oracle) and concurrency tests, in the ledger image's tester stage (`examples/ledger_service/docker/Dockerfile.builder`), next to `boxpp_core_tests` |
| HTTP client transport | `core/tests/client/CurlTransportTest.cpp`: `CurlTransport` against a small HTTP/1.1 server on 127.0.0.1 inside the test, counting connections (kept alive, shared across threads); built with libcurl on POSIX |
| Service runtime pieces | `core/tests/service/`: `WsEnvelopeTest`, `TgTextParsingTest`, `TgRepliesTest`, `RmqDispatchTest`, `NamedResourcesTest`, `LogPreviewTest`, `TelegramModelsTest`, `HandlerGuardTest` (a handler that throws becomes the transport's error), `ServiceErrorsTest` (`boxpp::ServiceError`, its builders and kinds' statuses, `boxpp::ServiceResult`), `StorageResultTest` (`boxpp::StorageResult`, `StorageResult<void>`, `asServiceError` and `ServiceResult::of(StorageResult)`), `ResultMacrosTest` (`TRY` and `OR_<status>` over storage results, our services' clients' results (`ServiceClientResult`), our own results and a step's refusal: 503 for a storage call that didn't get through; for another service's call 502 for its 5xx or no answer and 500 for its 4xx, 404 included; our own failure passed on; each status for an empty optional or array or another service's `null`, `boxpp::statusError`), `RmqResultTest` (which failures a RabbitMQ consumer requeues: Unavailable and BadGateway), `outbox/OutboxDeliveryTest` (at-least-once delivery over an in-memory `boxpp_outbox`, `MemoryOutboxStore`, with `ScriptedSender`s: verdicts, backoff, ordering keys, refusals and `deliveryOf`). Their runtime sources are listed in `core/CMakeLists.txt` (`BOXPP_TESTS_SERVICE_SOURCES`). Test pure logic here, not live servers, except `storage/`: what each database's failures become (`postgres/PostgresErrorsIntegrationTest`, `mysql/MysqlErrorsIntegrationTest`: a duplicate key, a refused statement, a lock timeout, a deadlock, a killed connection, each provoked on the tester stage's server and skipped without one; `redis/RedisErrorsTest`: every redis++ error kind, a wrong type on the tester's Redis, an unreachable port), which only a real server can say |

`service/tests/E2E_TEST_PLAN.md` is a wish list. It describes no existing tests.

## What a change must verify

| Change | Minimum |
| --- | --- |
| Generator or `boxpp_*.py` rule | Python tests for the rule and its errors; a fixture plus a C++ test when the emitted code changes; Docker build |
| Spec dialect / transport key | The above, plus the demo uses it and is tested live (`run-demo` skill) |
| Adapter | Docker build (nlohmann) **and** a RapidJSON build (`-DBOXPP_USE_RAPIDJSON_ADAPTER=ON`). The Docker build doesn't cover RapidJSON, so if you didn't run it, say so |
| SQL adapter | Both databases' integration tests (they run in Docker) |
| Runtime macro or lifecycle | Docker build: macros only expand inside a service's endpoint files. Then a live check of the affected transport |
| Settings YAML | Docker build, plus the demo's settings and Terraform still start the service |
| `cmake/BoxppCodegen.cmake` | Both Docker builds: the demo's (boxpp as the top-level project) and the ledger's (boxpp added with `add_subdirectory()` by the service) |
| Dockerfile | Keep the colour flags (`-fdiagnostics-color=always`, `CMAKE_COLOR_DIAGNOSTICS=ON`, `CLICOLOR_FORCE=1`, `--gtest_color=yes`). Never skip or detach the tester stage. The stages are `deps` (apt, Conan, Ninja, ccache), `test-servers` (Redis, MySQL, PostgreSQL on `deps`), `builder` (the sources; ccache in a BuildKit cache mount, so a rebuild compiles only what changed), `tester` (`test-servers` plus the builder's `/app`) and `runtime` (from `tester`); `tidy`
(the naming check, `docker build --target tidy`) is built only when asked for, so the image
doesn't wait for it. Keep anything a source change shouldn't redo out of `builder` |

Report what ran, with counts (for example "181 Python, 566 C++ tests"), and say
what didn't run and why.
