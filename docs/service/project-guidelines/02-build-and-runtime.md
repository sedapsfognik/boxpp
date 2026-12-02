# Build And Runtime

The service runtime is not a standalone binary. It compiles to an OBJECT library
(`boxpp_service`, alias `boxpp::service`) that a consuming service links into its
executable. Building it in isolation is only useful for compile/format checks;
runtime behavior is exercised through a consumer such as `examples/demo_service`.

## Prerequisites

1. **Python 3.** The boxpp generators are Python scripts invoked from CMake custom
   commands. `python3` must be on `PATH`. The runtime's settings headers
   (`settings/BaseSettings.hpp`, …) do not exist in the source tree; they are
   generated from `service/settings/*.yaml` into the build tree at build time, so
   any "the API is X" claim about them needs a configured build.

2. **Conan + CMake (>= 3.15).** Dependencies come from Conan. Configure from the
   repository root (`BOXPP_BUILD_SERVICE=ON`, the default):

   ```bash
   conan install . --output-folder=build --build=missing \
         -s build_type=Release -s compiler.cppstd=20
   cmake -S . -B build -DCMAKE_TOOLCHAIN_FILE=build/conan_toolchain.cmake \
         -DCMAKE_BUILD_TYPE=Release
   cmake --build build --target boxpp_service
   ```

## Dependencies

Declared in the root `conanfile.txt` (`CMakeDeps` + `CMakeToolchain` +
`VirtualBuildEnv`, `*:shared=False`, Pistache shared):

| Dependency | Purpose |
| --- | --- |
| `pistache` | HTTP server / router (`HttpServiceBase`) |
| `openssl` | JWT HMAC-SHA512, TLS |
| `spdlog` | Logging (`Logger`, `spdlog::info/...`) |
| `sqlpp11` + `libmysqlclient` | Typed MySQL access + driver |
| `libpq` | PostgreSQL driver for the sqlpp11 PostgreSQL connector |
| `amqp-cpp` + `libevent` | RabbitMQ client + event loop |
| `libcurl` | HTTP client transport (used by generated clients) |
| `date` | Date/time |
| `protobuf` | On-the-wire protobuf models |
| `nlohmann_json` | JSON reader/writer |
| `boost` | Beast, used by the WebSocket server |
| `rapidjson`, `gtest` | boxpp core's alternate JSON adapter and test suite |

Redis is **not** a Conan dependency. When `BOXPP_WITH_REDIS=ON`, CMake
`find_path`/`find_library` locate `cpp_redis` from `$HOME/.local`, `/usr/local`,
or `/opt/homebrew`. It (and its `tacopie` dependency) must be installed
separately; the demo Dockerfile builds it from source.

## CMake Targets

| Target | Kind | Meaning |
| --- | --- | --- |
| `boxpp_service` (`boxpp::service`) | OBJECT | The library: `service/src/*.cpp` + `boxpp_service_settings` objects |
| `boxpp_service_settings` | OBJECT | Settings validators generated from `service/settings/*.yaml`; deliberately has **no** dependency on `boxpp_service` to avoid a cycle |
| `boxpp_service_settings_codegen` | custom | Runs the generator over `service/settings/*.yaml` |
| `<ServiceName>_generated_code` | OBJECT | Per-service router + model validators + protobuf (defined by `boxpp_generate_protocol()` in `cmake/BoxppCodegen.cmake`) |
| `boxpp_service_format` | custom (ALL) | Runs `clang-format -i` over `service/src/*.cpp` + `service/include/**/*.hpp` (excludes `generated/`) |

Key wiring facts:

- `boxpp_service` `PUBLIC`-links `boxpp::core`, Pistache, spdlog, nlohmann_json,
  sqlpp11, libmysqlclient, libpq, date, curl, amqpcpp, libevent, OpenSSL, protobuf,
  Boost headers, plus `boxpp_service_settings`.
- `service/include/` is exported as a `PUBLIC` include directory, so consumers
  include the headers as `<boxpp/service/BaseService.hpp>`,
  `<boxpp/service/HttpRoutes.hpp>`, etc.
- The generated settings are included as `"generated/cpp/settings/Settings.hpp"`
  and `<settings/BaseSettings.hpp>`; `boxpp_service_settings` exports the matching
  include directories from the build tree.

## The Redis Option

```cmake
option(BOXPP_WITH_REDIS "Build the boxpp service runtime with Redis support (cpp_redis + tacopie)" ON)
```

- Default is **ON**.
- When ON: compiles `RedisClient.cpp`, defines `BOXPP_WITH_REDIS`, links
  `cpp_redis`.
- When OFF: `RedisClient.cpp` is filtered out of the sources and the macro is not
  defined, so `#ifdef BOXPP_WITH_REDIS` blocks in `BaseService.hpp` (the
  `redis_` member and `getRedis()` accessors) vanish.
- Consumers can force it off (e.g. `set(BOXPP_WITH_REDIS OFF CACHE BOOL "" FORCE)`
  before `add_subdirectory(boxpp)`). Any
  `#include <boxpp/service/RedisClient.hpp>` or `getRedis()` call in library code
  MUST stay inside `#ifdef BOXPP_WITH_REDIS` so the OFF build keeps compiling.

## Runtime Shape (as driven by a consumer)

A consuming `main.cpp` typically:

1. Reads a JSON settings file into the generated aggregate `Settings`
   (`settings->read<boxpp::NlohmannJsonReader>(json)`).
2. Constructs the service (which passes the individual settings blocks to
   `boxpp::BaseService`).
3. Calls the service's `start()`.

Exact lifecycle semantics — and the drift between `docs/ServiceStructure.md` and
`service/src/BaseService.cpp` around who runs the blocking HTTP loop — are documented in
`03-public-api-and-lifecycle.md`. Read that before writing or reviewing a
`main.cpp` or lifecycle change.

## Formatting

```bash
# via CMake (runs as part of ALL when clang-format is found)
cmake --build build --target boxpp_service_format
# or directly, from the repository root
clang-format -i -style=file service/include/boxpp/service/*.hpp service/src/*.cpp
```

The `boxpp_service_format` target invokes `clang-format -i -style=file`. Note that
**no `.clang-format` is committed in this repository**: `-style=file` searches
ancestor directories, so formatting resolves against a user config or falls back to
the clang-format default. Match the existing file style; do not fight the
formatter. Never format files under `generated/`. If you want deterministic
formatting, adding a committed `.clang-format` is a reasonable improvement (record
it under `decisions/`).
