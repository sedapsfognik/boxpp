# Build And Dependencies

## Toolchain

- Language: C++ (the runtime headers use `std::optional`, `std::string_view`, and
  `if constexpr` → C++17 minimum). `core/CMakeLists.txt` declares
  `target_compile_features(boxpp_core PUBLIC cxx_std_17)`; the root
  `CMakeLists.txt` defaults `CMAKE_CXX_STANDARD` to 20 when the including project
  has not set it (the service runtime is C++20).
- Generators: Python 3 (invoked as `python3`). `enum`, `external_type`, `proto`,
  and the `service`/client generators use `PyYAML`; `model_validator_code_generator.py`
  uses a **hand-written YAML subset parser** (mirrors the legacy `SchemaParser.cpp`).
- Package manager: Conan, generators `CMakeDeps` + `CMakeToolchain`.
- Formatter: clang-format via the `boxpp_core_format` target.

## Dependencies (`core/conanfile.txt`)

The root `conanfile.txt` holds the full dependency set (core + service runtime +
examples + tests); `core/conanfile.txt` lists only what `core/` needs:

| Package | Version | Used by |
| --- | --- | --- |
| `nlohmann_json` | 3.11.3 | default JSON adapter; test data setup |
| `rapidjson` | cci.20230929 | alternate JSON adapter |
| `protobuf` | 3.21.12 | protobuf adapters + `protoc` for `.proto` codegen |
| `pistache` | 0.4.25 | HTTP header/form-data/url-params adapters (brings OpenSSL, libevent) |
| `gtest` | 1.14.0 | test executable (`[test_requires]`) |
| `boost` | 1.82.0 | Boost.Regex (header-only) for `pattern` validation — never `std::regex`: libstdc++'s recurses per character and crashed the process on a ~100 KB value |
| `redis-plus-plus` | 1.3.15 | Redis adapters (`adapters/redis/redis_plus_plus`) |

Static libraries by default (`shared=False`). libcurl is **not** in
`core/conanfile.txt` (the root `conanfile.txt` does provide it);
`CurlTransport`/`ServiceProcess` are built only if CMake finds `CURL`.

## CMake Options

| Option | Default | Effect |
| --- | --- | --- |
| `BOXPP_USE_RAPIDJSON_ADAPTER` | `OFF` | Compile RapidJSON adapter instead of nlohmann; defines `BOXPP_USE_RAPIDJSON_ADAPTER` (else `BOXPP_USE_NLOHMANNJSON_ADAPTER`) |
| `BOXPP_BUILD_TESTS` | `ON` | Generate test code from `core/tests/spec/` and build `boxpp_core_tests` |
| `BOXPP_BUILD_CURL_TRANSPORT` | `ON` | Build `CurlTransport`/`ServiceProcess` **iff** `find_package(CURL)` succeeds; defines `BOXPP_HAS_CURL_TRANSPORT` |
| `BOXPP_BUILD_SERVICE` (root) | `ON` | Also build the service runtime (`service/`, `boxpp::service`) |
| `BOXPP_BUILD_EXAMPLES` (root) | `ON` when boxpp is the top-level project | Build `examples/demo_service` (requires `BOXPP_BUILD_SERVICE`) |

**Compile-time JSON adapter selection:** exactly one JSON implementation is
linked. This keeps the binary smaller and avoids extra vtable indirection (root
`README.md` "JSON Adapter Selection"). Do not attempt runtime selection between
nlohmann and RapidJSON.

## Configure And Build

Configure from the repository root with the Conan toolchain:

```bash
conan install . --output-folder=build --build=missing \
      -s build_type=Release -s compiler.cppstd=20

# nlohmann (default)
cmake -S . -B build -DCMAKE_TOOLCHAIN_FILE=build/conan_toolchain.cmake \
      -DCMAKE_BUILD_TYPE=Release
cmake --build build

# RapidJSON adapter
cmake -S . -B build-rj -DCMAKE_TOOLCHAIN_FILE=build/conan_toolchain.cmake \
      -DCMAKE_BUILD_TYPE=Release -DBOXPP_USE_RAPIDJSON_ADAPTER=ON
cmake --build build-rj
```

Add `-DBOXPP_BUILD_SERVICE=OFF` to build only `core/`. `core/CMakeLists.txt`
forces the Conan `protoc` (`Protobuf_PROTOC_EXECUTABLE`) so system `protoc` is not
used.

## Build Artifacts And Targets

| Target | What it is |
| --- | --- |
| `boxpp_core` / `boxpp::core` | the static library |
| `boxpp_core_tests` | GTest executable (only when `BOXPP_BUILD_TESTS=ON`), built at `build/core/boxpp_core_tests` |
| `boxpp_core_types_codegen` | generates boxpp's own strong types (`spec/types`: `uuid`, `base64`) into `boxpp::` (`<boxpp/types/generated/…>`) |
| `boxpp_core_tests_enum_codegen`, `boxpp_core_tests_models_codegen`, `boxpp_core_tests_proto_gen` | `ALL` targets that regenerate test code from `core/tests/spec/` |
| `boxpp_core_format` | `ALL` target running clang-format over library + hand-written + generated sources |

Note: `boxpp_core_format` is an `ALL` target, so a normal build runs clang-format and
edits files in place. See `10-code-conventions-and-idioms.md` for the missing
`.clang-format` caveat.

## Consuming The Library

There are no install/export rules; consume boxpp from source with
`add_subdirectory`:

```cmake
add_subdirectory(boxpp)
target_link_libraries(my_target PRIVATE boxpp::core)
```

See `05-consumer-integration.md` for code generation wiring.

## Secrets

There are no secrets, tokens, or credentials in this repo, and there should be
none. It is a library + generators; it does not load config or call external
services at build time (beyond `protoc`).
