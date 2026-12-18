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

Everything runs through one command, `tools/boxpp <command>` (`--help` lists
them): `models`, `enums`, `proto`, `types`, `js-enums`, `qml-models`, `service`,
`service-headers`, `service-settings`, `cpp-client`, `js-client`, `sql-databases`, `uses-protobuf`, `sql-tables`, and
`db new|snapshot|check`. Outputs are `-o <dir or file>`; `models`, `enums` and
`proto` take several specs. `boxpp_codegen/cli.py` parses the arguments and calls
each module's `run(...)`; a `SpecError` or `ValueError` becomes `ERROR: …` and exit
status 1.

The code is one package, `tools/boxpp_codegen/`: `spec/` reads and checks specs,
`emit/` turns them into files, `common/` holds what every module shares.

| Module | Does |
| --- | --- |
| `spec/types.py` | **The** type registry. Every generator resolves field types through it (`primitives.py` holds the root primitives, `external.py` reads legacy `type: external` specs into it) |
| `spec/models.py` | Reads model specs (`load_spec`) and flattens derived models; checks narrowing, `const:` and `unique: override` (`flatten_model`, `const_kind`), that no model nests itself (`check_nesting`), and that no field is named `fields` (every model has `fields()`) |
| `spec/service.py` | **The** service reader: `load_service_spec`, one function per transport key (`http_operations`, `ws_operations`, `tgbot_operations`, `rmq_queues`/`rmq_operations`, `chron_operations`), `message_types()`, `service_settings()` / `settings_model()` (`settings: <Model>`, which must derive from `<Name>SettingsBase`), `parse_auth()` (each endpoint's `auth:`; a root one is refused); `resources.clients` and `client/<name>` keys are refused (the services a service calls are `ClientSettings` fields of its settings model). Raises `ServiceSpecError` |
| `spec/resources.py` | `resources:` of a service spec, and resolving names (`load_resources`, `resolve`, `accessor_name`). `sql_databases()` lists the SQL databases (`boxpp sql-databases`, for CMake) |
| `spec/settings.py` | A service's settings model generated from its `resources:`, `<Name>SettingsBase` (`settings_base_spec`): `base` and a required field per resource, `<name>_<kind>` (`resource_key`), strict. It has no file: `load_spec` / `index_models` read it from the service spec as `<Service>.yaml#settings`. `boxpp service-settings <spec>` writes its C++ |
| `spec/enums.py` | The one enum reader: `parse_enum_yaml`, `find_enum_spec` |
| `common/` | `naming.py` (`pascal`, `camel`), `output.py` (`write_file`: atomic, only when changed; `banner`), `errors.py` (`SpecError`, the base of every spec error) |
| `emit/models.py` | Model YAML → five files (global, or in `--model-namespace`'s namespace: boxpp's own `boxpp::ServiceError`; `_in_model_namespace` wraps each file's code, its includes outside): `<Model>.hpp` (the model, declared) and `<Model>.cpp` (its constructor, getters, `fields()`, operators; a getter, a `Fields` member and a `create` parameter are the field's name in camelCase, `camel_case(field_name)`, while every JSON key, reader/writer call and error text keeps `field_name`); `<Model>Validator.hpp` (declared; its last line includes `<Model>Validator.tpp`, the template members: `create<Reader>(source)`, `write<Output>()`, a one-field model's `create(value)`) and `<Model>Validator.cpp` (every other member). `read(reader)` reads from an open `DataReader`. Nested models by value, fields in the spec's order everywhere (`_unique_fields`), `==`/`!=`/`<`, `digest()` (with `addTo(boxpp::Fnv1a&)`) and `toJson()` (through `boxpp::writeJsonText`, so `<Model>.cpp` includes its validator) on every model, `M::Fields` with `create(Fields)` and `fields()`, `array<SomeEnum>` as a vector of the enum, a strict model (`--strict`, or a spec with `strict: true`: the generated settings model and what derives from it) refusing a key it has no field for (`DataReader::unknownField`) (`spec-dialect.md`, "Models"), and on a derived model `to<Ancestor>()` by value for every ancestor up the `type:` chain (`_generate_upcasts`; `spec-dialect.md`, "Derived models"). `<Model>Validator.hpp` includes `<Model>.hpp` first (it names `M::Fields`). An enum spec goes to `emit/enums.py` |
| `emit/types.py` | Strong types → `generated/cpp/types/<Name>.hpp` / `.cpp` and its `std::hash`, `<Name>Hash.hpp` / `.cpp` (`run`; `--list` names them for CMake); a number derives from `boxpp::StrongNumber` and lists its `lineage` (`core/src/boxpp/types/StrongNumberArithmetic.hpp` holds the operators); `run_boxpp` writes boxpp's own (`uuid`, `base64`) |
| `emit/enums.py`, `emit/js_enums.py` | Enums: `<Name>.hpp` (the `enum class` alone), `<Name>Conversions.hpp` / `.cpp` (`toString`, `toStringStd`, `toInt`, and the specializations of boxpp's `fromString`, `fromInt`, `allValues` from `<boxpp/EnumConversions.hpp>`; every value in the spec's order), `<Name>Groups.hpp` / `.cpp` when the spec has `groups:`, `set_groups:` or `pot_type:`; `--list` names them for CMake. And `BoxppEnums.js` |
| `emit/proto.py` | Model YAML → `.proto` (then `protoc`). A model field is its message, imported from the same folder or, for `requests/`, from the models root (shared models such as a `Funds`; `protoc` gets the root as a second `--proto_path`); an `integer_enum` `int32`, a `string_enum` `string` |
| `emit/service.py` | The generated base of the service class: `name: <Name>` → `<Name>Base` (`<Name>Base.hpp` / `.cpp`, `base_class_name`): `using SettingsModel` (the spec's `settings:` model or `<Name>SettingsBase`) and `readSettings(json)` (what `boxpp::runService` reads the settings with), the protected constructor that takes it, `getSettings()`, `getResources()` (each resource's field, by name, for `BaseService`), the resource accessors, `using GeneratedBase`, the `setup*Routes()`; no clients (the written class builds them from its settings' `ClientSettings` fields); `onInit`/`onShutdown` are left to the class the team writes (`class <Name> final : public <Name>Base`). One endpoint header per key (`endpoints/`: its macros, including `<Name>Base.hpp`; an HTTP endpoint's `AUTH_CHECK` from its `auth:`, `BOXPP_AUTH_KEY` / `BOXPP_AUTH_JWT` with the credential's place), and per HTTP endpoint its `Result` (`results/<Name>Result.hpp` / `.cpp`: one constructor per declared status, `of(boxpp::ServiceResult<Body>)` (`Body` a vector for `json::array`, an optional for `json::optional`, whose empty value is sent as `null`) and `failed(boxpp::ServiceError)`, which answer a declared `json::Error`/`none` status through `boxpp::errorStatus` and boxpp's 500 otherwise, `_of_and_failed`); `--list` names the files for CMake |
| `emit/service_headers.py` | HTTP `headers:` → header validators (`.hpp` / `.cpp`), typed by `models/http_headers/<header-name>.yaml` (lowercase; another case is refused); `list_models` names them for CMake |
| `emit/cpp_client.py`, `emit/js_client.py` | Clients: one class per HTTP server, C++ (`<Service><Server>Client.hpp` / `.cpp`; `--list`: built from `(transport, const ClientSettings&)`, plus a `JwtProvider` when the server has a `jwt(…)` endpoint; `const` members and `const` methods) and TypeScript. Each endpoint's credential goes where its `auth:` says (`credentialHeader`, `bearer`, `withCredentialParameter`): the key, or a token of the JWT provider. A C++ method takes each request model (body, query, path) as its `Model::Fields` (a list body as `std::vector<Model::Fields>`) and builds it with its validator first; a refusal is the call's error, nothing sent, status 400 for a boxpp service's client and 0 for a third party's (`_gen_model`, `_gen_model_list`, `_refused_status`). A boxpp service's client answers `boxpp::ServiceClientResult<T>` / `ServiceClientVoidResult`, a `third_party: true` spec's `boxpp::ClientResult<T>` / `ClientVoidResult` (`_result_template`); a `json::optional<Model>` response is `std::optional<Model>`, empty for `null` (`parseJsonOptionalResponse`; TypeScript `Model | null`). A query model is found anywhere under `models/`. At least once (docs/proposals/OUTBOX.md), per server beside the client: `<Service><Server>AtLeastOnce` (the client's endpoints and parameters, writing the call's JSON — `body`, `query`, `path`, `headers`, never a credential — through a `boxpp::OutboxWriter`; an `idempotent: false` or multipart endpoint `= delete`; `_alo_*`), `<Service><Server>Sender` (a `boxpp::OutboxSender`: the stored call read back into the request models and sent through the client, `boxpp::deliveryOf(status)` or a 207's `getVerdictOf`; `_sender_*`) and, for a server with a 207 endpoint, `<Service><Server>Verdicts` (one `getVerdictOf` per 207 answer type); the client gets `using AtLeastOnce` and `kName` (`"<Service>/<server>"`, the outbox row's client) |
| `emit/qml_models.py` | QML models (`<Model>.qml`, `qmldir`, `BoxppModels.js`). There is no QML client |
| `emit/sql_tables.py` | `schema.sql` → sqlpp11 table headers (`db::<resource>::<Table>`), through sqlpp11's ddl2cpp |
| `db.py` | A service's migrations: `new` (`--outbox`: the one creating boxpp's `boxpp_outbox`, PostgreSQL), `snapshot`, `check` (`db/<resource>/`) |
| `cli.py` | `tools/boxpp`: the arguments of every command |
| `boxpp-terraform` | Runs Terraform from its pinned image |

## Wiring (`cmake/BoxppCodegen.cmake`)

- A consumer's `protocol/CMakeLists.txt` calls
  `boxpp_generate_protocol(NAMESPACE <ns> [SPEC_DIR] [GENERATED_DIR] [PROTOBUF AUTO|ON|OFF])`. It defines:
  - `service_protocol_{models,types,enums,settings,proto,client}_codegen`
  - per service: `<Name>_service_codegen` and `<Name>_headers_codegen`
  - `<Name>_generated_code` (OBJECT: the service's generated base and its Results; links
    `service_protocol_validators` and `boxpp::service`)
  - `service_protocol_validators` (STATIC: every model, strong type, enum, header model
    and protobuf source, compiled once)
  - `service_protocol_client` (STATIC, not in `all`: the C++ clients; it links `boxpp::service`,
    which defines what the at-least-once forms and senders call)
- `PROTOBUF AUTO` (the default) generates and compiles the models' protobuf
  messages only when an HTTP endpoint of one of the services has a `protobuf::`
  body or response (`boxpp uses-protobuf`, `spec/service.py` `uses_protobuf`);
  `ON` always does, `OFF` never. The protobuf targets exist either way. An endpoint
  header includes a message's `.pb.h` and `HttpProtobufBody.hpp` (the protobuf reader) or the
  protobuf writer only when that endpoint reads or writes protobuf.
- Every generated `.cpp` is compiled, in a unity build (8 to a translation unit):
  `service_protocol_validators` (with boxpp's precompiled model headers,
  `cmake/BoxppPrecompiledHeaders.cmake`), `<Name>_generated_code` (the Results; the generated base
  class on its own), `service_protocol_client`, core's test fixtures, the settings and the
  Telegram models. So a generated `.cpp` declares nothing at file scope but its class's
  members (or an enum's functions): no anonymous namespace, `static` or macro.
- Which files a strong type, an enum, a service and a client make comes from the
  generator itself, at configure time (`boxpp types|enums|service|cpp-client … --list`), so
  CMake compiles every `.cpp`; the enum and type specs are configure dependencies. A model
  always makes the same five files. boxpp's own types (`types --boxpp`) are compiled into
  `boxpp_core`.
- The service specs are configure dependencies: they are read at configure time
  (the HTTP header models, protobuf).
- Each service's settings model, `<Name>SettingsBase`, is generated from its spec into
  `generated/cpp/models/` (`boxpp service-settings`, compiled with the models); every model's codegen
  depends on the service specs, since a spec's `settings:` model derives from it. boxpp's own settings
  models (`service/settings/`) are generated `--strict`.
- The clients of the services a service calls are generated from the called services' specs (into
  `generated/cpp/clients/`, `examples/billing_service/cmake/BillingProtocol.cmake`: `billing_clients`) and
  linked by the service's own code, which builds them; the generated base doesn't use them.
- `GENERATED_DIR` must be a folder named `generated`: generated code includes its
  siblings as `"generated/cpp/…"`.
- Every `models/` subfolder (`core/`, `storage/`, `requests/`, …; not `http_headers/`) is an
  include directory of the generated code, so a model includes the models it nests by file name
  wherever they live.
- `boxpp_generate_sql_tables()` generates sqlpp11 tables from a committed
  `db/<resource>/schema.sql`. A SQL resource with no `db/<resource>/` folder is a database the
  service uses but doesn't own (a read replica, another service's): no tables, no migrations, no
  snapshot (`boxpp db` skips it), and the environments say where it is (`database_aliases` locally).
- Every command is `COMMAND ${BOXPP_CLI} <command> …` and depends on
  `${BOXPP_CODEGEN_DEPENDS}` (`tools/boxpp` plus every `.py` of the package, globbed),
  so a new module needs no `DEPENDS` edit. Both are cache variables, so a project that
  adds boxpp with `add_subdirectory()` (a parent scope, like `examples/ledger_service`)
  sees them when it calls the functions.
- The target names of `boxpp_generate_protocol()` are global: one protocol per CMake
  tree (`examples/ledger_service` builds standalone for that reason). The service codegen also depends on
  every model spec, and a derived model's codegen on every model spec
  (`_boxpp_model_extra_depends`). `core/CMakeLists.txt` defines the same two
  variables for a standalone core build.
- The HTTP header models a service has (its codegen outputs) come from
  `boxpp service-headers <spec> --list` at configure time, so they follow
  `spec/service.py`.
- `core/CMakeLists.txt` generates the test fixtures (`core/tests/spec/`) into
  `core/tests/generated/`. `service/CMakeLists.txt` generates the settings from
  `service/settings/*.yaml`, the Telegram Bot API models from `service/telegram/*.yaml`
  (`boxpp_service_telegram`) and boxpp's own models from `service/spec/{models,enums}/*.yaml`
  (`boxpp_service_models`: `boxpp::ServiceError`, `boxpp::ServiceErrorType`, `boxpp::StorageError`, `boxpp::StorageErrorType`, with `--model-namespace boxpp`).

## Rules

- A generator failure is fatal: exit non-zero and let CMake stop. Never write
  partial output.
- Reject a removed or wrong spec form with a `SpecError` subclass that names the
  key and shows the correct form (see how `http_operations` rejects `paths:`).
  Don't keep fallbacks for old notations.
- One rule lives in one place. `spec/` reads and validates; `emit/` only emits
  what it is given. Every service generator reads the spec through
  `spec/service.py`, and every spec file is read with PyYAML (`load_spec`), never
  line by line.
- Every generated file starts with `common.output.banner(<generator>, <spec file>)`
  (after `.pragma library` in a QML JS file), and is written with `write_file`.
- Generators need only Python 3 and PyYAML. A new required tool breaks every
  consumer's build. The output is not run through `clang-format`: what the
  generator writes is what compiles, the same on every machine.
- Emitted C++ follows `cpp-code.md` "No throw" and "No crash" like hand-written code:
  no `throw`, no throwing library call (`*opt` after its check, never `.value()` on an
  optional; nlohmann `find()` / `is_…()` before `get<…>()`, `dump()` with
  `error_handler_t::replace`), no subscript (a range-for), no `new` (a model's constructor
  takes its `ConstructKey`, which only its validator can make, so only it builds one, with
  `std::make_shared`), and `noexcept` on every emitted function (the generated base declares no
  handler: handlers are the macros' plain functions, `service-runtime.md`, "Handlers"). A handler
  result the HTTP `Result` can't send (a null, refused or unwritable model), or a failure whose
  status the endpoint doesn't declare, is boxpp's 500 with a generic Error, the detail logged
  (`internalError`). `test_nothrow_generated.py` runs `tools/boxpp-nothrow` on the C++ of the
  fixtures, boxpp's types, the settings, the Telegram models, boxpp's own models (`ServiceError`), the
  demo and the ledger.
- The emitted file names, class shapes and macro names are a contract
  (`BOXPP_ENDPOINT_<op>_*`, `BOXPP_WS_ENDPOINT_…`, `BOXPP_TG_ENDPOINT_…`,
  `BOXPP_CHRON_ENDPOINT_…`). Renaming
  them breaks consumers.
- Emitted C++ follows `cpp-code.md` "Files" and "Readable at first sight" like hand-written
  code: one class, enum or set of functions per file; no function body in a `.hpp` (a
  template's members in a `.tpp` the `.hpp` includes last); no `enable_if` or other
  template metaprogramming, no immediately-invoked lambda. A model's `kField` constants are
  `static constexpr` data, so they stay in its header; their getters are defined in its `.cpp`.

## Changing a generator

1. Change the generator, or the `boxpp_codegen` module that owns the rule.
   For a refactor, snapshot first: `python3 core/tests/tools/snapshot_generators.py <dir>`
   (the demo and ledger protocols, the settings, the Telegram models, the fixtures)
   before and after, then `diff -r` — only intended differences may remain.
2. Add a fixture under `core/tests/spec/` (models/, types/, enums/…) when the
   generated C++ changes.
3. Add Python tests in `core/tests/tools/` for the new rules **and** for every
   error a spec can now hit (`assertRaisesRegex` on the message).
4. Add a C++ test that compiles and runs the generated code
   (`core/tests/types/`, `core/tests/service/`…).
5. Update the demo when the dialect changed, then run the Docker build.
6. Update `.claude/rules/spec-dialect.md` and `README.md`.
