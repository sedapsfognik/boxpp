---
paths:
  - "tools/**"
  - "cmake/**"
  - "core/tests/spec/**"
  - "core/tests/tools/**"
  - "**/CMakeLists.txt"
---

# Generators and their wiring

## Map (`tools/`)

| Module | Does |
| --- | --- |
| `boxpp_types.py` | **The** type registry. Every generator resolves field types through it |
| `boxpp_models.py` | Flattens derived models, checks narrowing, `const:` and `unique: override` (`flatten_model`, `const_kind`) |
| `boxpp_resources.py` | Reads `resources:` from a service spec and resolves names (`load_resources`, `resolve`, `accessor_name`) |
| `model_validator_code_generator.py` | Model/enum YAML → `<Model>.hpp`, `<Model>Validator.hpp`, an empty `.cpp`. Uses a hand-written YAML subset parser on purpose; don't swap it for PyYAML |
| `type_code_generator.py` | Strong types → `generated/cpp/types/<Name>.hpp`; with `--boxpp` it writes boxpp's own (`uuid`, `base64`) |
| `enum_code_generator.py`, `js_enum_code_generator.py` | Enums |
| `proto_code_generator.py` | Model YAML → `.proto` (then `protoc`) |
| `service_code_generator.py` | Service YAML → the service class, one endpoint header per key, route tables. Also validates every transport key: `_collect_operations` (HTTP), `_collect_ws_operations`, `_collect_tgbot_operations`, `_collect_rmq_queues`/`_collect_rmq_operations`, chron, `message_types()` |
| `service_headers_code_generator.py` | HTTP `header:` parameters → header validators |
| `cpp_client_code_generator.py`, `js_client_code_generator.py`, `qml_client_code_generator.py`, `qml_model_code_generator.py` | Clients: one class per HTTP server for C++ and TypeScript; QML still emits one class |
| `external_type_code_generator.py` | Legacy `type: external` specs, read into the registry |
| `boxpp_db.py` | A service's migrations: `new`, `snapshot`, `check` (`db/<resource>/`) |
| `boxpp_sql_tables.py` | `schema.sql` → sqlpp11 table headers (`db::<resource>::<Table>`) |
| `boxpp-terraform` | Runs Terraform from its pinned image |

## Wiring (`cmake/BoxppCodegen.cmake`)

- A consumer's `protocol/CMakeLists.txt` calls
  `boxpp_generate_protocol(NAMESPACE <ns> [SPEC_DIR] [GENERATED_DIR])`. It defines:
  - `service_protocol_{models,types,enums,settings,proto,client}_codegen`
  - per service: `<Name>_service_codegen` and `<Name>_headers_codegen`
  - `<Name>_generated_code` (OBJECT, links `boxpp::service`)
  - `service_protocol_validators`
- `GENERATED_DIR` must be a folder named `generated`: generated code includes its
  siblings as `"generated/cpp/…"`.
- `boxpp_generate_sql_tables()` generates sqlpp11 tables from a committed
  `db/<resource>/schema.sql`.
- Dependencies: the service codegen depends on `boxpp_models.py` and every model
  spec, and a derived model's codegen depends on every model spec
  (`_boxpp_model_extra_depends`). If you add a module that a generator imports,
  add it to the `DEPENDS` list too, or edits won't trigger regeneration.
- The inline Python scan that finds HTTP header models matches the key shape
  `^http/[^/]+/(get|post|put|delete|patch)(/|$)`. Change it whenever the HTTP key
  changes.
- `core/CMakeLists.txt` generates the test fixtures (`core/tests/spec/`) into
  `core/tests/generated/`. `service/CMakeLists.txt` generates the settings from
  `service/settings/*.yaml`.

## Rules

- A generator failure is fatal: exit non-zero and let CMake stop. Never write
  partial output.
- Reject a removed or wrong spec form with a `ValueError` that names the key and
  shows the correct form (see how `_collect_operations` rejects `paths:`). Don't
  keep fallbacks for old notations.
- One rule lives in one place. The service generator validates a key, and the
  client generators just read the validated shape. Shared parsing goes in a
  `boxpp_*.py` module, not copied into four generators.
- Keep generators runnable as `python3 <tool> <args>`, needing only PyYAML. A new
  required tool breaks every consumer's build.
- Generated output is formatted with `clang-format` only when it's installed. Never
  depend on it for correctness.
- The emitted file names, class shapes and macro names are a contract
  (`BOXPP_ENDPOINT_<op>_*`, `BOXPP_WS_ENDPOINT_…`, `BOXPP_TG_ENDPOINT_…`,
  `BOXPP_CHRON_ENDPOINT_…`). Renaming
  them breaks consumers.

## Changing a generator

1. Change the generator, or the shared `boxpp_*.py` module that owns the rule.
2. Add a fixture under `core/tests/spec/` (models/, types/, enums/…) when the
   generated C++ changes.
3. Add Python tests in `core/tests/tools/` for the new rules **and** for every
   error a spec can now hit (`assertRaisesRegex` on the message).
4. Add a C++ test that compiles and runs the generated code
   (`core/tests/types/`, `core/tests/service/`…).
5. Update the demo when the dialect changed, then run the Docker build.
6. Update `.claude/rules/spec-dialect.md` and `README.md`.
