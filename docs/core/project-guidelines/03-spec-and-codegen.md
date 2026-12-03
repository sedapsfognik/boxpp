# Spec Language And Codegen

The YAML spec is the public contract of the codegen tool. Consumers write specs;
the generators emit code. Treat the spec dialect and the generated code shape as
API — change them deliberately.

## Spec Kinds

Every spec declares a root-level `type:`. `model_validator_code_generator.py`
fails fast if it is missing (`_get_schema_type` / `_generate_from_file`).

| `type:` | Meaning | Primary generator |
| --- | --- | --- |
| `object` | a model with `properties` | `model_validator_code_generator.py` → model + validator |
| another model's name, with `properties` | a **derived model** (flattened, then an `object`) | `boxpp_models.py` + every model-reading generator |
| `string_enum` / `integer_enum` | an enum | `enum_code_generator.py` (also handled inline by the model generator) |
| a primitive or a type name, no `properties` (in `spec/types/`) | a **derived type** | `boxpp_types.py` (registry, used by every generator) + `type_code_generator.py` (strong C++ types) |
| `external` | legacy spelling of a derived type with a C++ representation | `external_type_code_generator.py` (read into the registry) |
| `service` | HTTP service definition | `service_code_generator.py`, `service_headers_code_generator.py`, `*_client_code_generator.py` |
| a primitive or derived type, in `models/http_headers/` | header model | referenced from service specs |

## Model Specs

Authoritative example: root `README.md` "Model Spec". Fields live under
`properties:` and are **required by default** (`FieldConstraint.is_required = True`
in `tools/model_validator_code_generator.py`).

Supported property types (`_is_custom_type` / `_parse_yaml_property`):

- Integers: `i8 i16 i32 i64 u8 u16 u32 u64` — validated against the type's natural
  bounds, plus optional `minimum` / `maximum`.
- Floats: `f32 f64`.
- `string` — with optional `pattern`, `minLength`, `maxLength`.
- `bool`.
- `json` — opaque JSON blob.
- References: a `PascalCase` name resolves to another model (nested object) or an
  enum (`_resolve_field_refs`).
- Wrappers: `optional<T>` (field may be absent) and `array<T>`, composable as
  `optional<array<T>>`.
- `nullable: true` — field may be JSON `null` (distinct from `optional`, which is
  about absence).
- Derived types (`spec/types/`, and boxpp's `uuid`, `base64`, `timestamp`, `ms`)
  resolve through the type registry — see "Derived Types" below.

Generated per object spec (`_generate_from_file`):

- `<Type>.hpp` — immutable model: `const` getters only, private constructor,
  `friend` validator, all-`const` members (root `README.md` "Generated Model").
- `<Type>Validator.hpp` — header-only validator with `create(...)` overloads and
  `write<T>(...)`.
- `<Type>Validator.cpp` — intentionally empty ("all validator logic is
  header-only") — kept for CMake source-list compatibility.

The validator is the **only** way to construct a model, so any model instance is
valid by construction. `create()` returns `CreateResult<Model>` (model + optional
error); `write<T>()` returns `WriteResult<T>`.

## Enum Specs

`tools/enum_code_generator.py` (docstring lists the full grammar):

- `type: string_enum` (values are names) or `integer_enum` (values are
  `Name: <int>`); bare list items in a `string_enum` auto-index.
- Optional sections: `groups` (inline `bool isX()` helpers), `set_groups`
  (`get_x()` → `const std::set<underlying>&`), `pot_type` (a `get_pot_type_str()`
  switch), `string_aliases` (extra `from_string()` entries / `to_string`
  overrides).
- Emits `<Enum>.hpp` with `to_string`, `fromString<T>`, `fromInt<T>`.

## Derived Types

`tools/boxpp_types.py` is the one type registry; every generator (models,
protobuf, headers, JS/QML/C++ clients) resolves field types through it.

- **Sources:** boxpp's `spec/types/` (`uuid`, `base64`, `timestamp`, `ms`), the
  project's `spec/types/` (found by walking up to 3 levels from the spec being
  generated), and legacy `type: external` specs. One namespace: a duplicate name,
  a primitive name, an unknown parent or a cycle fails generation.
- **Chain:** `type:` names the parent; the chain ends at a root primitive — the
  wire type everywhere. Constraints (`minimum`, `maximum`, `minLength`,
  `maxLength`, `pattern`) are inherited and may only narrow (widening fails
  generation); patterns accumulate (all must match). A field may narrow its
  type further. Array elements are checked by their type; the field's own
  `minLength`/`maxLength` stay the array's.
- **C++ (`TypeInfo.kind`):**
  - `strong` (default) — `type_code_generator.py` writes
    `generated/cpp/types/<Pascal(name)>.hpp` in the protocol namespace:
    `create(value)` → `boxpp::ValueResult<T>`, `value()`, `==`/`!=`/`<`,
    `std::hash`; private constructor, **no conversions to or from any other
    type** (owner's decision: a `NoteId` is never an `id` or a `TableId`).
    Generated validators build them through `boxpp::detail::StrongTypeAccess`
    after validating the wire value.
    boxpp's own strong types (`uuid`, `base64`) are generated the same way, once,
    by boxpp core (`type_code_generator.py --boxpp`) into `boxpp::`
    (`<boxpp/types/generated/<name>.hpp>`); protocols never generate them. The
    hand-written `<boxpp/types/<name>.hpp>` includes the class and adds free
    functions (`generateUuid()`, `encodeBase64()`, `decodeBase64()`).
    `cpp.class` is rejected: behaviour goes in free functions, never in a
    hand-written copy of a class the spec already describes.
  - `representation` — spec `cpp.type`, `cpp.from`, `cpp.to`, `cpp.include`: an
    existing C++ type whose shape differs from the wire value (`std::chrono::…`),
    no class. The only kind with a `cpp:` block. Must derive from a primitive.
    A strong type derived from it gets that C++ type as `value_type`.
- **Model generator:** a derived-type field reuses the external-type path (read
  the primitive, wrap; unwrap to write) and is validated in `createFromMemory`
  against the merged constraints (this also enforces constraints on legacy
  external fields, which were silently ignored before).
- **Fixtures/tests:** `core/tests/spec/types/` + `core/tests/spec/models/TypedRecord.yaml`
  (C++: `core/tests/types/test_derived_types.cpp`); registry rules:
  `core/tests/tools/test_boxpp_types.py` (run by the demo Dockerfile).

## Derived Models

`tools/boxpp_models.py`: a model spec whose root `type:` is another model's name
(`is_derived_model`). It may omit `properties:` (a model that adds nothing, e.g.
`CreateNoteRequest: type: NoteContent`); without properties a spec is a derived
model only when its parent is not a type in the registry, so `NoteId: type: id`
and header specs like `X-Request-Id: type: uuid` stay types. `flatten_model()` finds the parent anywhere under the
protocol's `spec/` (`index_models`), recursively, and produces a plain
`type: object` spec: parent fields first (in order, narrowed by the child),
then the child's own. Narrowing rules are enforced there (`ModelSpecError`);
see the module docstring.

- Model, protobuf, JS client and QML generators flatten derived specs before
  their usual parsing (`render_yaml` emits a line-oriented form for the
  hand-written parsers).
- Protobuf numbers: root model fields 1…99, each derivation level's own fields
  from `level*100+1`; `protoNumber:` pins a number (any model).
- C++: flattened classes, no inheritance; the derived validator has
  `static std::shared_ptr<Parent> toParent(const Model&)` (explicit, always
  succeeds; converts narrowed strong types back with `.value()` /
  `StrongTypeAccess`).
- `const:` (required integer or string fields, within the field's range /
  length / pattern; a child cannot change an inherited const): the model generator moves the field out of the
  members (`SwaggerObjectDef.consts`) and emits `static constexpr T kField = …`
  (`std::string_view` for a string) plus a static getter; reading accepts the field absent or equal to N, writing
  always writes it, `toParent()` passes the constant.
- `unique: override` (on a required integer or string field the model declares itself,
  without `const:`; a child cannot re-declare it) makes the model a family base.
  Family membership and per-family uniqueness of the consts are checked by
  `service_code_generator.message_types()`, where WebSocket messages (integer
  type_id), Telegram commands (string command) and RabbitMQ queues (any integer
  or string field, read from the body) use them.
- CMake: a derived spec's codegen depends on every model spec
  (`_boxpp_model_extra_depends` in `cmake/BoxppCodegen.cmake`).
- Fixtures/tests: `core/tests/spec/models/{Animal,Dog,Puppy}.yaml`,
  `core/tests/types/test_derived_models.cpp`, `core/tests/tools/test_boxpp_models.py`;
  families: `core/tests/spec/models/{TableMessage,JoinTable,LeaveTable,BotCommand,Greet}.yaml`,
  `core/tests/types/test_message_families.cpp`.

### Legacy external types

`type: external` specs describe a C++ type that already exists (not generated).
Fields (`external_type_code_generator.py`, `ExternalTypeInfo`):

- `transport_type` — a boxpp primitive used on the wire (must be in
  `VALID_TRANSPORT_TYPES`);
- `cpp.gen_type` — the C++ type (e.g. `std::chrono::milliseconds`);
- `cpp.wrap` / `cpp.unwrap` — expressions converting transport ↔ gen_type; each
  **must contain the `{value}` placeholder** (validated);
- `cpp.include` — the header to include.

The model generator auto-discovers external specs by walking **up to 3 parent
directories** from the schema file and scanning for `type: external` (see
`main()` in `model_validator_code_generator.py`). Location is by content, not by a
fixed folder. Example: `core/tests/spec/external/Milliseconds.yaml`.

## Service Specs

`service_code_generator.py` accepts **three** input shapes (`_collect_operations`):

1. Minimal boxpp format: an explicit `operations:` list.
2. Compact `method/path` keys: `get/health`, `post/balance`,
   `post/private/balance` (method ∈ get/post/put/delete/patch).
3. Swagger 2.0 `paths:` with per-method operations.

Per operation it detects body model, headers, `multipart/form-data`, `query`, and
`path` parameter models. Companion generators:
`service_headers_code_generator.py` builds validators for `header:` parameters;
`cpp_client_code_generator.py` builds a header-only `<Service>Client.hpp` with one
typed method per endpoint that reuses the same validators for
serialize/deserialize and takes an injected `IHttpTransport`. See root `README.md`
"Service Design" for the endpoint grammar (authorization `jwt` / `api_key`, path +
query validated together via `UrlParamsReader`).

## Regeneration Rules

- Generated code is **not committed**: `.gitignore` ignores `**/generated/`,
  `*.pb.cc`, `*.pb.h`, `*.proto`. Everything under a `generated/` tree is a build
  product.
- CMake regenerates on build. For tests, `add_custom_command`s call the Python
  tools whenever a `core/tests/spec/*.yaml` or the tool itself changes (`DEPENDS` in
  `core/CMakeLists.txt`).
- `cmake/GenerateValidators.cmake` and `cmake/GenerateProtos.cmake` glob a spec
  dir and `FATAL_ERROR` on the first generator failure — a broken spec breaks the
  build, by design.
- The proto path is two-step: YAML → `.proto` → `protoc --cpp_out`. Test protos
  use `--package boxpp.testproto --syntax proto2`.
- Generators run `clang-format` on their output when available
  (`_run_clang_format`), silently skipping if clang-format is absent.

## Changing A Generator

1. Update the generator in `tools/`.
2. Add or extend a fixture under `core/tests/spec/` (models/enums/types/external/…).
3. Regenerate and build `boxpp_core_tests`; confirm the emitted code compiles.
4. Add/adjust a test that exercises the new construct end to end.
5. Update `05-consumer-integration.md` and root `README.md` if the spec dialect or
   generated shape changed.
