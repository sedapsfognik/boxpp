# Testing And Verification

## What Exists

- **GTest C++ suites** under `core/tests/`, discovered via `gtest_discover_tests` into
  the `boxpp_core_tests` executable (built when `BOXPP_BUILD_TESTS=ON`, the default).
- **YAML fixtures** under `core/tests/spec/` (`models/`, `enums/`, `external/`,
  `external_models/`, `external_invalid/`) that are turned into code at build time.
- **One Python generator test**: `core/tests/tools/test_external_type_code_generator.py`
  (stdlib `unittest`), covering `load_external_types()` and validation.

Test coverage areas (directory = area): `core/tests/adapters/*` (nlohmann, rapidjson,
protobuf, pistache header/form-data, url params, sqlpp), `core/tests/validators/*`
(per-field, object, integration, memory safety), `core/tests/enum/*`, `core/tests/model/*`.

The Redis round-trip tests (`core/tests/adapters/redis/`) require a Redis server
at `localhost:6379`; the demo Dockerfile's `tester` stage starts one before running
`boxpp_core_tests`.

## Build-Time Codegen For Tests

`core/CMakeLists.txt` regenerates test code before compiling `boxpp_core_tests`:

- `boxpp_core_tests_enum_codegen` → enums from `core/tests/spec/enums/*.yaml`
- `boxpp_core_tests_models_codegen` → models/validators from `core/tests/spec/models/*.yaml`
- `boxpp_core_tests_proto_gen` → `.proto` + `protoc` from the same model specs

All emit into `core/tests/generated/` (gitignored). `add_dependencies(boxpp_core_tests ...)`
guarantees generation runs first. Editing a fixture or a generator triggers
regeneration via `DEPENDS`.

## Adapter-Conditional Test Sources

The JSON adapter choice filters test sources (`core/CMakeLists.txt`):

- RapidJSON build: excludes `core/tests/adapters/nlohmann/*` and `core/tests/model/nlohmann/*`,
  but still compiles the nlohmann adapter sources because many tests use
  `NlohmannJsonReader` for test-data setup.
- nlohmann build: excludes `core/tests/adapters/rapidjson/*` and `core/tests/model/rapidjson/*`.

When adding a test that depends on a specific JSON adapter, place it under the
matching `nlohmann/` or `rapidjson/` subdir so this filter works.

## Static Registration Linking

`boxpp_core_tests` links the library with `-force_load` (Apple) / `--whole-archive`
(other) so adapter self-registration objects are not stripped. If you add a new
self-registering adapter and its tests can't find a reader/writer at runtime,
suspect the whole-archive linking, not the registry logic.

## Verification Commands

Run from the repository root:

```bash
conan install . --output-folder=build --build=missing \
      -s build_type=Release -s compiler.cppstd=20
cmake -S . -B build -DCMAKE_TOOLCHAIN_FILE=build/conan_toolchain.cmake \
      -DCMAKE_BUILD_TYPE=Release
cmake --build build --target boxpp_core_tests   # regenerates + builds tests (a full build also runs boxpp_core_format)
./build/core/boxpp_core_tests                   # or: ctest --test-dir build/core --output-on-failure

# repeat with the other JSON adapter for adapter-touching changes
cmake -S . -B build-rj -DCMAKE_TOOLCHAIN_FILE=build/conan_toolchain.cmake \
      -DCMAKE_BUILD_TYPE=Release -DBOXPP_USE_RAPIDJSON_ADAPTER=ON
cmake --build build-rj --target boxpp_core_tests && ./build-rj/core/boxpp_core_tests

# Python generator tests
python3 -m unittest discover -s core/tests/tools
```

## Blast Radius

| Change | Minimum verification |
| --- | --- |
| New/changed field validator or reader/writer | build both JSON adapters; add `core/tests/adapters` or `core/tests/validators` cases |
| Model generator change | add a `core/tests/spec/models/*.yaml` fixture; confirm generated code compiles and a model test passes |
| Enum generator change | add a `core/tests/spec/enums/*.yaml`; assert to/from string/int and any group helper |
| External-type change | extend `core/tests/tools/test_external_type_code_generator.py` and/or `core/tests/spec/external*` |
| Service/client generator change | generate against a fixture spec and compile the emitted header |
| CMake option / dependency | configure+build clean from the repository root; verify `boxpp::core` (and, when built, `boxpp::service` and `examples/demo_service`) still build |

There is no committed CI. State residual risk explicitly when infrastructure
(e.g. `protoc`, libcurl, RapidJSON package) blocks a verification path.
