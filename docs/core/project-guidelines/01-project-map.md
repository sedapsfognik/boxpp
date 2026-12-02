# Project Map

## Top-Level Layout

| Path | Role |
| --- | --- |
| `README.md` | Philosophy + full public API tour (models, validators, adapters, services, JSON adapter selection) + build steps |
| `CMakeLists.txt` | Repository root: options `BOXPP_BUILD_SERVICE`, `BOXPP_BUILD_EXAMPLES`; includes `cmake/BoxppCodegen.cmake`, adds `core/`, `service/`, `examples/demo_service/` |
| `core/CMakeLists.txt` | `boxpp_core` / `boxpp::core` library target, core options, test codegen wiring, format target |
| `conanfile.txt` | Full Conan dependency set (core, service runtime, examples, tests) |
| `core/conanfile.txt` | Core-only Conan dependencies |
| `cmake/` | `GenerateValidators.cmake`, `GenerateProtos.cmake`, `BoxppCodegen.cmake` (`boxpp_generate_protocol()`) |
| `core/include/boxpp/` | Public headers — runtime library API (umbrella `<boxpp/boxpp.hpp>`) |
| `core/src/` | Library implementations (`.cpp`) |
| `tools/` | Python code generators (the codegen tool) |
| `core/tests/` | GTest suites, YAML spec fixtures, one Python generator test |
| `service/` | The service runtime (`boxpp::service`); documented in `docs/service/` |
| `examples/demo_service/` | Reference service built on boxpp |

## Runtime Library (`core/include/boxpp/`, `core/src/`)

| Area | Key files | Role |
| --- | --- | --- |
| Umbrella header | `core/include/boxpp/boxpp.hpp` | Single include exposing the whole library |
| Model base | `core/include/boxpp/model/model.hpp` (`IModel`), `core/include/boxpp/model/model_validator.hpp` (`IModelValidator`, `CreateResult`, `WriteResult`) | Base types generated code inherits/uses |
| Reader/Writer interfaces | `core/include/boxpp/adapters/data_reader.hpp` (`IDataReader`), `core/include/boxpp/adapters/data_writer.hpp` (`IDataWriter`) | Format-agnostic field access |
| Registry + factories | `core/include/boxpp/adapters/adapter_registry.hpp`, `reader_factory.hpp`, `writer_factory.hpp` | MIME-type → reader/writer selection |
| JSON adapters | `core/include/boxpp/adapters/json/nlohmann/*`, `core/include/boxpp/adapters/json/rapidjson/*` | One is compiled in (see 02) |
| Protobuf adapters | `core/include/boxpp/adapters/protobuf/*` | Read/write `google::protobuf::Message` |
| Pistache adapters | `core/include/boxpp/adapters/pistache/*` | URL params, headers, form-data readers |
| SQL adapters | `core/include/boxpp/adapters/mysql/sqlpp/*`, `core/include/boxpp/adapters/postgres/sqlpp/*` | Row/result readers and row writer per database, over sqlpp11 (`adapters/<source>/<library>/`) |
| SQL adapter internals | `core/include/boxpp/adapters/detail/sqlpp_*_base.hpp`, `core/src/adapters/detail/` | Database-agnostic bases the MySQL/PostgreSQL adapters derive from; not public API |
| Field validators | `core/include/boxpp/validators/field/*` | Per-type constraint checks |
| Object validators | `core/include/boxpp/validators/object/*`, `core/include/boxpp/validators/object_validator.hpp` | Whole-object validation |
| HTTP client | `core/include/boxpp/client/http_transport.hpp` (`IHttpTransport`, `ClientResult`), `curl_transport.hpp`, `service_process.hpp` | Client-side transport (optional) |

Only the JSON `.cpp` for the selected adapter is compiled; see the `BOXPP_SOURCES`
assembly in `core/CMakeLists.txt`.

## Codegen Toolchain (`tools/`)

| Generator | Input → Output |
| --- | --- |
| `model_validator_code_generator.py` | model/enum YAML → `<Type>.hpp`, `<Type>Validator.hpp`, `<Type>Validator.cpp` (empty; validators are header-only) |
| `enum_code_generator.py` | enum YAML → `<Enum>.hpp` (to/from string/int, groups, set_groups, pot_type, aliases) |
| `external_type_code_generator.py` | `type: external` YAML → in-memory registry used by other generators (module + validation CLI) |
| `proto_code_generator.py` | model YAML → `.proto`, then `protoc` → `.pb.cc/.pb.h` |
| `service_code_generator.py` | service YAML → C++ service interface header |
| `service_headers_code_generator.py` | service YAML → validator classes for HTTP headers |
| `cpp_client_code_generator.py` | service YAML → header-only `<Service>Client.hpp` |
| `js_client_code_generator.py`, `js_enum_code_generator.py` | service/enum YAML → JavaScript client/enums |
| `qml_client_code_generator.py`, `qml_model_code_generator.py` | service/model YAML → QML client/models |

The CMake helper modules `cmake/GenerateValidators.cmake` and
`cmake/GenerateProtos.cmake` batch these generators over a spec directory and
`FATAL_ERROR` on any non-zero exit.

## Ownership Boundaries

| Concern | Owner |
| --- | --- |
| Runtime reader/writer/validator API | this repo (`core/include/boxpp/`, `core/src/`) |
| YAML spec dialect + generated code shape | this repo (`tools/`) |
| Invoking generation for a real service, wiring generated targets | `cmake/BoxppCodegen.cmake` (`boxpp_generate_protocol()`) + the consuming project's `protocol/CMakeLists.txt` |
| Writing the actual `spec/*.yaml` for a domain | consuming project |
| Transitive deps (protobuf, Pistache, nlohmann/RapidJSON, GTest) | Conan (`conanfile.txt`, `core/conanfile.txt`) |

## Common Change Entrypoints

| Change | Start here |
| --- | --- |
| New/changed runtime reader or writer | `core/include/boxpp/adapters/…`, `core/src/adapters/…`, register in adapter `.cpp`, add `core/tests/adapters/…` |
| New field constraint or type | `core/include/boxpp/validators/field/…` + `tools/model_validator_code_generator.py` (`_parse_yaml_property`, `FieldConstraint`) + a `core/tests/spec/models/*.yaml` |
| New YAML spec construct | the relevant generator in `tools/` + a fixture under `core/tests/spec/` + a test |
| Enum feature (group/alias) | `tools/enum_code_generator.py` + `core/tests/spec/enums/*.yaml` + `core/tests/enum/…` |
| Service/endpoint generation | `tools/service_code_generator.py`, `service_headers_code_generator.py`, `cpp_client_code_generator.py` |
| Build option / dependency | `core/CMakeLists.txt` options, `conanfile.txt`, `core/conanfile.txt` |
| Formatting | `boxpp_core_format` target (`make`-driven; runs clang-format `-style=file`) |

## Related In-Repo Consumers

`cmake/BoxppCodegen.cmake` wraps the generators for services; the service runtime
(`service/`, which generates its own settings from `service/settings/*.yaml`) and
`examples/demo_service/` are consumers. Use them to see real generation wiring,
not for core internal design.
